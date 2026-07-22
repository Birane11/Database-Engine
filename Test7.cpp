#include <iostream>
#include <cassert>
#include <cstring>
#include <filesystem>
#include <fstream>
#include "page.h"
#include "diskManager.h"
#include "bufferPool.h"
#include "WAL.h"
#include "Recovery.h"

namespace fs = std::filesystem;

static void pass(const char* name) {
    std::cout << "  \xE2\x9C\x94  " << name << "\n";
}

// ── Test 1: WAL basic append ──────────────────────────────────────────────────

void test_wal_append() {
    std::cout << "\n[WAL append]\n";

    const std::string path = "./test_wal.log";
    if (fs::exists(path)) fs::remove(path);

    {
        WAL wal(path);
        assert(wal.current_lsn() == 0);

        lsn_t l1 = wal.logBegin();
        assert(l1 == 1);
        pass("logBegin returns LSN 1");

        char data[PAGE_SIZE] = {};
        std::strcpy(data, "hello WAL");
        lsn_t l2 = wal.logWrite(0, data);
        assert(l2 == 2);
        pass("logWrite returns LSN 2");

        lsn_t l3 = wal.logCommit();
        assert(l3 == 3);
        pass("logCommit returns LSN 3");

        assert(wal.current_lsn() == 3);
        pass("current_lsn tracks correctly");
    }

    // Log file should exist and have correct size
    assert(fs::exists(path));
    size_t expected_size = LogRecord::SIZE * 3;
    assert(fs::file_size(path) == expected_size);
    pass("log file has correct size (3 records)");

    fs::remove(path);
}

// ── Test 2: Recovery replays committed writes ─────────────────────────────────

void test_recovery_basic() {
    std::cout << "\n[Recovery — basic]\n";

    const std::string db_path  = "./test_recovery.dbf";
    const std::string log_path = "./test_recovery.log";
    if (fs::exists(db_path))  fs::remove(db_path);
    if (fs::exists(log_path)) fs::remove(log_path);

    // Write a page to the WAL and commit, but do NOT flush it to the db file
    // (simulating a crash after commit but before page flush)
    char page_data[PAGE_SIZE] = {};
    std::strcpy(page_data, "committed data that survived the crash");

    {
        WAL wal(log_path);
        wal.logBegin();
        wal.logWrite(0, page_data);
        wal.logCommit();
        // WAL is flushed (logCommit does this), but we never write to db file
    }

    // Simulate crash — db file is empty / doesn't have the page yet
    // Run recovery
    int restored = Recovery::recover(log_path, db_path, /*verbose=*/true);
    assert(restored == 1);
    pass("recovery restores 1 committed page");

    // Verify the page data made it to the db file
    {
        diskManager dm(db_path);
        assert(dm.pageCount() >= 1);

        char read_buf[PAGE_SIZE] = {};
        dm.readPage(0, read_buf);
        assert(std::string(read_buf) == "committed data that survived the crash");
    }
    pass("recovered page contains correct data");

    fs::remove(db_path);
    fs::remove(log_path);
}

// ── Test 3: Uncommitted writes are NOT replayed ───────────────────────────────

void test_recovery_no_commit() {
    std::cout << "\n[Recovery — uncommitted writes ignored]\n";

    const std::string db_path  = "./test_nocommit.dbf";
    const std::string log_path = "./test_nocommit.log";
    if (fs::exists(db_path))  fs::remove(db_path);
    if (fs::exists(log_path)) fs::remove(log_path);

    char page_data[PAGE_SIZE] = {};
    std::strcpy(page_data, "this should NOT survive");

    {
        WAL wal(log_path);
        wal.logBegin();
        wal.logWrite(0, page_data);
        // No logCommit — simulates crash before commit
    }

    int restored = Recovery::recover(log_path, db_path);
    assert(restored == 0);
    pass("uncommitted write is not replayed");

    fs::remove(db_path);
    fs::remove(log_path);
}

// ── Test 4: Multiple transactions, only committed ones survive ────────────────

void test_recovery_partial_commit() {
    std::cout << "\n[Recovery — partial commit]\n";

    const std::string db_path  = "./test_partial.dbf";
    const std::string log_path = "./test_partial.log";
    if (fs::exists(db_path))  fs::remove(db_path);
    if (fs::exists(log_path)) fs::remove(log_path);

    char p0[PAGE_SIZE] = {}; std::strcpy(p0, "page 0 - committed");
    char p1[PAGE_SIZE] = {}; std::strcpy(p1, "page 1 - NOT committed");
    char p2[PAGE_SIZE] = {}; std::strcpy(p2, "page 2 - committed");

    {
        WAL wal(log_path);

        // Transaction 1 — commits
        wal.logBegin();
        wal.logWrite(0, p0);
        wal.logCommit();

        // Transaction 2 — crashes before commit
        wal.logBegin();
        wal.logWrite(1, p1);
        // No commit

        // Transaction 3 — commits
        wal.logBegin();
        wal.logWrite(2, p2);
        wal.logCommit();
    }

    int restored = Recovery::recover(log_path, db_path, /*verbose=*/true);
    assert(restored == 2);  // pages 0 and 2 only
    pass("2 committed pages restored, uncommitted page 1 skipped");

    {
        diskManager dm(db_path);
        char buf[PAGE_SIZE] = {};
        dm.readPage(0, buf);
        assert(std::string(buf) == "page 0 - committed");
        dm.readPage(2, buf);
        assert(std::string(buf) == "page 2 - committed");
    }
    pass("page 0 and page 2 contain correct data after recovery");

    fs::remove(db_path);
    fs::remove(log_path);
}

// ── Test 5: Corrupted/partial log record is safely ignored ────────────────────

void test_recovery_corrupted_log() {
    std::cout << "\n[Recovery — corrupted log]\n";

    const std::string db_path  = "./test_corrupt.dbf";
    const std::string log_path = "./test_corrupt.log";
    if (fs::exists(db_path))  fs::remove(db_path);
    if (fs::exists(log_path)) fs::remove(log_path);

    char p0[PAGE_SIZE] = {}; std::strcpy(p0, "good committed data");

    {
        WAL wal(log_path);
        wal.logBegin();
        wal.logWrite(0, p0);
        wal.logCommit();
    }

    // Append garbage to simulate a partial/corrupted record after the commit
    {
        std::ofstream junk(log_path, std::ios::app | std::ios::binary);
        char garbage[64] = "xxxx corrupted record mid-write xxxx";
        junk.write(garbage, 64);
    }

    // Recovery should still succeed — stops at the corrupted record
    int restored = Recovery::recover(log_path, db_path);
    assert(restored == 1);
    pass("recovery stops at corrupted record and still restores committed data");

    {
        diskManager dm(db_path);
        char buf[PAGE_SIZE] = {};
        dm.readPage(0, buf);
        assert(std::string(buf) == "good committed data");
    }
    pass("good committed data is intact despite corrupted tail");

    fs::remove(db_path);
    fs::remove(log_path);
}

// ── Test 6: Checkpoint clears prior history ───────────────────────────────────

void test_checkpoint() {
    std::cout << "\n[WAL checkpoint]\n";

    const std::string db_path  = "./test_checkpoint.dbf";
    const std::string log_path = "./test_checkpoint.log";
    if (fs::exists(db_path))  fs::remove(db_path);
    if (fs::exists(log_path)) fs::remove(log_path);

    char p0[PAGE_SIZE] = {}; std::strcpy(p0, "pre-checkpoint page");
    char p1[PAGE_SIZE] = {}; std::strcpy(p1, "post-checkpoint page");

    {
        WAL wal(log_path);

        // Transaction before checkpoint
        wal.logBegin();
        wal.logWrite(0, p0);
        wal.logCommit();

        // Checkpoint — all pages up to here are already on disk
        wal.logCheckpoint();

        // Transaction after checkpoint
        wal.logBegin();
        wal.logWrite(1, p1);
        wal.logCommit();
    }

    // Recovery should only replay post-checkpoint records
    int restored = Recovery::recover(log_path, db_path, /*verbose=*/true);
    assert(restored == 1);  // only post-checkpoint page
    pass("only post-checkpoint committed page replayed");

    fs::remove(db_path);
    fs::remove(log_path);
}

// ── main ──────────────────────────────────────────────────────────────────────

int main() {
    std::cout << "=== Phase 7 Tests (WAL + Crash Recovery) ===\n";
    try {
        test_wal_append();
        test_recovery_basic();
        test_recovery_no_commit();
        test_recovery_partial_commit();
        test_recovery_corrupted_log();
        test_checkpoint();
        std::cout << "\n\xE2\x9C\x85  All Phase 7 tests passed.\n";
    } catch (const std::exception& e) {
        std::cerr << "\n\xE2\x9D\x8C  Exception: " << e.what() << "\n";
        return 1;
    }
    return 0;
}