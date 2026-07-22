#pragma once
 
#include <string>
#include <fstream>
#include <mutex>
#include "page.h"

/**
 * DiskManager
 *
 * Handles all raw I/O between memory and the database file on disk.
 * It knows nothing about what a page contains — it just reads and
 * writes fixed-size PAGE_SIZE blocks at deterministic offsets.
 *
 * File layout:
 *   Byte offset of page N = N * PAGE_SIZE
 *
 * This means page lookups are O(1): no scanning, no metadata headers.
 * The page_id IS the address.
 *
 * Thread safety: guarded by a mutex — only one thread does I/O at a time.
 * In a real system you'd use io_uring or async I/O; this keeps it simple.
 */
class diskManager
{
    private:
        string db_file;
        fstream db_io;
        uint32_t numPages = 0;
        mutex io_latch;

    /**
     * Opens (or creates) the database file at `db_file`.
     * Throws std::runtime_error if the file cannot be opened.
     */
    public:
    explicit diskManager(const string& db_file);
    ~diskManager();

    // Non-copyable — owns a file handle
    diskManager(const diskManager&) = delete;
    diskManager& operator=(const diskManager&) = delete;

     /**
     * Write PAGE_SIZE bytes from `page->data()` to the file at the
     * offset corresponding to `page_id`.
     *
     * If the page_id is beyond the current file size, the file is
     * extended.
     */
    void writePage(page_id_t pageId, const char* data);

    /**
     * Read PAGE_SIZE bytes from the file at the offset for 'page_id'
     * into 'data'. Caller must ensure 'data' is at least PAGE_SIZE bytes.
     *
     * Throws std::runtime_error if page_id >= num_pages_.
     */
    void readPage(page_id_t pageId, char* data);

    /**
     * Allocate a new page on disk and return its id.
     * This just bumps the page counter — the actual bytes are written
     * lazily when write_page is first called.
     */
    page_id_t allocatePage();

    inline uint32_t pageCount() const
    {
        return numPages;
    }

};
