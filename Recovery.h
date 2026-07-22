#pragma once

#include <string>
#include <fstream>
#include <vector>
#include <unordered_set>
#include <iostream>
#include "WAL.h"
#include "diskManager.h"

/**
 * Recovery
 *
 * Reads the WAL log file on startup and replays any committed
 * transactions whose pages may not have made it to the main database
 * file before a crash.
 *
 * Algorithm (simplified REDO-only):
 *
 *   1. Scan forward through the log from the beginning (or last
 *      checkpoint).
 *   2. Collect the set of committed transaction LSNs.
 *   3. Re-scan: for every WRITE record whose transaction committed,
 *      write the page image directly to the database file.
 *   4. Stop at the first record with a bad checksum — that's where
 *      the crash happened.
 *
 * After recovery, the database file is consistent with all committed
 * transactions and contains no partial writes from uncommitted ones.
 */
class Recovery {
public:
    /**
     * Run crash recovery.
     *
     * @param log_file   Path to the WAL log file
     * @param db_file    Path to the main database file
     * @param verbose    Print each replayed record if true
     * @return           Number of pages restored
     */
    static int recover(const std::string& log_file,
                       const std::string& db_file,
                       bool verbose = false)
    {
        std::ifstream in(log_file, std::ios::binary);
        if (!in.is_open()) {
            if (verbose) std::cout << "Recovery: no log file found — nothing to recover.\n";
            return 0;
        }

        // ── Pass 1: find all committed LSNs ──────────────────────────────────
        // We track which "begin" LSN committed.
        // (Simplified: treat every COMMIT as completing the most recent BEGIN.)
        std::vector<LogRecord> records;
        std::unordered_set<lsn_t> committed_lsns;

        lsn_t last_begin = INVALID_LSN;

        while (true) 
        {
            LogRecord rec;
            if (!read_record(in, rec)) break;  // bad checksum or EOF

            records.push_back(rec);

            if (rec.type == LogType::BEGIN) {
                last_begin = rec.lsn;
            } else if (rec.type == LogType::COMMIT && last_begin != INVALID_LSN) {
                // Mark every WRITE between this BEGIN and COMMIT as committed
                for (auto& r : records) {
                    if (r.lsn >= last_begin && r.lsn <= rec.lsn) {
                        committed_lsns.insert(r.lsn);
                    }
                }
                last_begin = INVALID_LSN;
            } else if (rec.type == LogType::CHECKPOINT) 
            {
                // Everything before checkpoint is already on disk — clear records
                records.clear();
                committed_lsns.clear();
                last_begin = INVALID_LSN;
            }
        }

        // ── Pass 2: replay committed WRITE records ────────────────────────────
        diskManager dm(db_file);
        int pages_restored = 0;

        for (const auto& rec : records) {
            if (rec.type != LogType::WRITE) continue;
            if (committed_lsns.find(rec.lsn) == committed_lsns.end()) continue;

            // Extend the file if needed
            while (rec.page_id >= static_cast<page_id_t>(dm.pageCount())) {
                dm.allocatePage();
            }

            dm.writePage(rec.page_id, rec.data);
            pages_restored++;

            if (verbose) 
            {
                std::cout << "Recovery: replayed WRITE lsn=" << rec.lsn << " page=" << rec.page_id << "\n";
            }
        }

        if (verbose) 
        {
            std::cout << "Recovery: complete — " << pages_restored << " page(s) restored.\n";
        }

        return pages_restored;
    }

private:
    // Read one record from the stream. Returns false if checksum fails or EOF.
    static bool read_record(std::ifstream& in, LogRecord& rec) {
        char buf[LogRecord::SIZE] = {};

        in.read(buf, static_cast<std::streamsize>(LogRecord::SIZE));
        if (in.gcount() < static_cast<std::streamsize>(LogRecord::SIZE)) {
            return false;  // EOF or partial record
        }

        size_t pos = 0;
        std::memcpy(&rec.lsn,     buf + pos, sizeof(lsn_t));    pos += sizeof(lsn_t);
        std::memcpy(&rec.type,    buf + pos, sizeof(LogType));   pos += sizeof(LogType);
        std::memcpy(&rec.page_id, buf + pos, sizeof(page_id_t)); pos += sizeof(page_id_t);
        std::memcpy(rec.data,     buf + pos, PAGE_SIZE);          pos += PAGE_SIZE;

        uint32_t stored_csum;
        std::memcpy(&stored_csum, buf + pos, sizeof(uint32_t));

        // Verify checksum
        uint32_t computed = compute_checksum(buf, pos);
        if (computed != stored_csum) {
            return false;  // corrupted or partial record — stop here
        }

        return true;
    }

    static uint32_t compute_checksum(const char* buf, size_t len) {
        uint32_t csum = 0xDEADBEEF;
        for (size_t i = 0; i < len; ++i) {
            csum ^= static_cast<uint8_t>(buf[i]);
            csum = (csum << 1) | (csum >> 31);
        }
        return csum;
    }
};