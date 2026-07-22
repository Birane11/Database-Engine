#pragma once

#include <string>
#include <fstream>
#include <cstdint>
#include <mutex>
#include "page.h"

// ── Log record types ──────────────────────────────────────────────────────────
enum class LogType : uint8_t 
{
    BEGIN      = 1,   // transaction started
    WRITE      = 2,   // page was modified (carries full page image)
    COMMIT     = 3,   // transaction committed — safe to apply
    CHECKPOINT = 4    // all dirty pages flushed at this point
};

// ── Log Sequence Number ───────────────────────────────────────────────────────
using lsn_t = uint64_t;
static constexpr lsn_t INVALID_LSN = 0;

// ── Log record layout (fixed-size for simplicity) ─────────────────────────────
// [lsn: 8][type: 1][page_id: 4][data: PAGE_SIZE][checksum: 4]
// Total = 8 + 1 + 4 + 4096 + 4 = 4113 bytes per record
//
// WRITE records carry the full after-image of the page.
// BEGIN/COMMIT/CHECKPOINT records leave data zeroed.
//
// Checksum: simple XOR over all preceding bytes in the record.
// If a record is partially written (crash during log append), the
// checksum won't match and recovery stops there.

struct LogRecord 
{
    lsn_t       lsn      = INVALID_LSN;
    LogType     type     = LogType::BEGIN;
    page_id_t   page_id  = INVALID_PAGE_ID;
    char        data[PAGE_SIZE] = {};   // after-image for WRITE records
    uint32_t    checksum = 0;

    static constexpr size_t SIZE =
        sizeof(lsn_t) + sizeof(LogType) + sizeof(page_id_t) + PAGE_SIZE + sizeof(uint32_t);
};

/**
 * WAL — Write-Ahead Log
 *
 * Append-only log file. Every page modification must be logged BEFORE
 * the page is written to the main database file.
 *
 * Usage:
 *   WAL wal("wal.log");
 *   lsn_t lsn = wal.logWrite(page_id, page_data);
 *   wal.logCommit();
 *   // now safe to write the page to disk
 */
class WAL 
{
public:
    explicit WAL(const std::string& log_file);
    ~WAL();

    WAL(const WAL&)            = delete;
    WAL& operator=(const WAL&) = delete;

    // Append a BEGIN record. Returns the LSN.
    lsn_t logBegin();

    // Append a WRITE record carrying the full page image. Returns LSN.
    lsn_t logWrite(page_id_t page_id, const char* page_data);

    // Append a COMMIT record. Flushes the log to disk before returning —
    // after this call the transaction is guaranteed durable.
    lsn_t logCommit();

    // Append a CHECKPOINT record (all pages currently flushed to disk).
    lsn_t logCheckpoint();

    // Force all buffered log data to disk (fsync equivalent).
    void flush();

    // Current LSN (last record appended)
    lsn_t current_lsn() const { return current_lsn_; }

    const std::string& log_path() const { return log_file_; }

private:
    lsn_t       append(LogType type, page_id_t page_id, const char* data);
    uint32_t    compute_checksum(const char* buf, size_t len) const;

    std::string   log_file_;
    std::ofstream log_out_;
    lsn_t         current_lsn_ = INVALID_LSN;
    std::mutex    latch_;
};