#include "WAL.h"
#include <stdexcept>
#include <cstring>

WAL::WAL(const std::string& log_file)
    : log_file_(log_file)
{
    // Open in append+binary mode — never overwrite existing log
    log_out_.open(log_file, std::ios::app | std::ios::binary);
    if (!log_out_.is_open()) {
        throw std::runtime_error("WAL: cannot open log file: " + log_file);
    }
}

WAL::~WAL() {
    if (log_out_.is_open()) {
        log_out_.flush();
        log_out_.close();
    }
}

// ── Checksum ──────────────────────────────────────────────────────────────────

uint32_t WAL::compute_checksum(const char* buf, size_t len) const {
    uint32_t csum = 0xDEADBEEF;
    for (size_t i = 0; i < len; ++i) {
        csum ^= static_cast<uint8_t>(buf[i]);
        csum = (csum << 1) | (csum >> 31); // rotate left 1
    }
    return csum;
}

// ── Core append ───────────────────────────────────────────────────────────────

lsn_t WAL::append(LogType type, page_id_t page_id, const char* data) {
    std::scoped_lock lock(latch_);

    lsn_t lsn = ++current_lsn_;

    // Serialise the record into a flat buffer
    char buf[LogRecord::SIZE] = {};
    size_t pos = 0;

    std::memcpy(buf + pos, &lsn,     sizeof(lsn_t));    pos += sizeof(lsn_t);
    std::memcpy(buf + pos, &type,    sizeof(LogType));   pos += sizeof(LogType);
    std::memcpy(buf + pos, &page_id, sizeof(page_id_t)); pos += sizeof(page_id_t);

    if (data) {
        std::memcpy(buf + pos, data, PAGE_SIZE);
    }
    pos += PAGE_SIZE;

    // Checksum covers everything before the checksum field itself
    uint32_t csum = compute_checksum(buf, pos);
    std::memcpy(buf + pos, &csum, sizeof(uint32_t));
    pos += sizeof(uint32_t);

    log_out_.write(buf, static_cast<std::streamsize>(pos));
    if (log_out_.fail()) {
        throw std::runtime_error("WAL: write failed for LSN " + std::to_string(lsn));
    }

    return lsn;
}

// ── Public API ────────────────────────────────────────────────────────────────

lsn_t WAL::logBegin() {
    return append(LogType::BEGIN, INVALID_PAGE_ID, nullptr);
}

lsn_t WAL::logWrite(page_id_t page_id, const char* page_data) {
    return append(LogType::WRITE, page_id, page_data);
}

lsn_t WAL::logCommit() {
    lsn_t lsn = append(LogType::COMMIT, INVALID_PAGE_ID, nullptr);
    flush();   // COMMIT must be durable before returning
    return lsn;
}

lsn_t WAL::logCheckpoint() {
    lsn_t lsn = append(LogType::CHECKPOINT, INVALID_PAGE_ID, nullptr);
    flush();
    return lsn;
}

void WAL::flush() {
    std::scoped_lock lock(latch_);
    log_out_.flush();
}
