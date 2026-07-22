#pragma once

#include <vector>
#include <functional>
#include <cstdint>
#include "bufferPool.h"
#include "HeapPage.h"

using namespace std;

/**
 * RID — Record ID
 *
 * Uniquely identifies a tuple's location: which page, and which slot
 * within that page's slot directory.
 */
struct RID 
{
    page_id_t  pageId;
    slot_id_t  slotId;

    bool operator==(const RID& o) const 
    {
        return pageId == o.pageId && slotId == o.slotId;
    }
};

/**
 * HeapFile
 *
 * Manages a collection of HeapPages for a single table. Rows are
 * inserted into whichever page has room; if no existing page fits,
 * a new page is allocated.
 *
 * This class keeps an in-memory list of the page_ids that belong to
 * this table. (In a real system this list would itself be persisted —
 * e.g. via a catalog page — but for this phase we keep it in memory.)
 */
class HeapFile {
public:
    explicit HeapFile(BufferPool* pool) : pool_(pool) {}

    /**
     * Insert raw tuple bytes. Finds a page with enough free space,
     * or allocates a new one. Returns the RID of the inserted tuple.
     */
    RID insertTuple(const vector<char>& data);

    /**
     * Fetch the raw bytes for a given RID. Returns false if the
     * RID points to a deleted tuple or invalid location.
     */
    bool getTuple(RID rid, vector<char>& outData);

    /**
     * Mark the tuple at `rid` as deleted (tombstone).
     */
    bool deleteTuple(RID rid);

    /**
     * Scan every non-deleted tuple across all pages, in page/slot order.
     * Calls `fn(rid, data)` for each one.
     */
    void scanAll(const function<void(const RID&, const vector<char>&)>& fn);

    // Number of pages allocated to this table so far
    size_t numPages() const 
    {
        return pageIds_.size(); 
    }

private:
    BufferPool* pool_;
    vector<page_id_t> pageIds_;  // pages belonging to this table, in alloc order
};