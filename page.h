#pragma once

#include <cstdint>
#include <cstring>
#include <array>
using namespace std;

// Page size matches OS virtual memory page size (4KB)
// This alignment is intentional, it minimizes partial page reads
// and maximizes cache efficiency at the OS level.

static constexpr uint32_t PAGE_SIZE = 4096;
static constexpr int32_t INVALID_PAGE_ID = -1;

using page_id_t = int32_t;

/**
 * Page
 *
 * The atomic unit of storage in our database. Every read and write
 * to disk happens in PAGE_SIZE chunks. A page is just a raw byte
 * array with a small header — it has no knowledge of what data it holds.
 * Higher layers (heap files, B-tree nodes) interpret the raw bytes.
 *
 * Header layout (first 8 bytes):
 *   [0..3]  page_id   (int32_t)
 *   [4]     is_dirty  (bool)
 *   [5..7]  reserved
 *
 * The remaining PAGE_SIZE - 8 bytes are usable data.
 */
class Page
{
    private:
      array<char, PAGE_SIZE> data_;   // raw bytes — the actual stored content
      page_id_t page_id = INVALID_PAGE_ID;
      bool is_dirty = false; // true if in-memory data differs from disk
      int pin_count = 0; // # of active users; can't evict if > 0

    public:
    // Wipe the page back to a clean slate (used when evicting / reusing a frame)
        void reset()
        {
            data_.fill(0);
            page_id = INVALID_PAGE_ID;
            is_dirty = false;
            pin_count = 0;
        }
        Page()
        {
            reset();
        }

        // Raw data access — upper layers cast this to their own layout structs
        inline char* data()
        {
            return data_.data();
        }
        inline const char* data() const
        {
            return data_.data();
        }
        inline page_id_t pageId() const
        {
            return page_id;
        }
        inline bool isDirty() const
        {
            return is_dirty;
        }
        inline int pinCount() const
        {
            return pin_count;
        }

        // Called by BufferPool when it hands this page to a caller
        inline void pin()
        {
            ++pin_count;
        }

        // Called by the caller when they're done with the page
        inline void unpin()
        {
            if(pin_count > 0)
            {
                --pin_count;
            }
        }
        inline void setDirty(bool dirty)
        {
            is_dirty = dirty;
        }
        inline void setPageId(page_id_t id)
        {
            page_id = id;
        }
};

