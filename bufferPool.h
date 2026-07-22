#pragma once
 
#include <vector>
#include <unordered_map>
#include <list>
#include <memory>
#include <mutex>
#include "page.h"
#include "diskManager.h"

using namespace std;

/**
 * BufferPool
 *
 * The buffer pool sits between callers and the DiskManager. It maintains
 * a fixed array of in-memory Page "frames". When a caller requests a page:
 *
 *   1. Cache hit  → return the frame directly (no disk I/O)
 *   2. Cache miss → find a free/evictable frame, load from disk, return it
 *
 * Eviction policy: LRU (Least Recently Used)
 *   Implemented with a doubly-linked list + hash map — the classic O(1) LRU.
 *   - The list keeps pages ordered from MRU (front) to LRU (back).
 *   - The map gives O(1) lookup from page_id → list iterator.
 *   - On access, move the node to the front.
 *   - On eviction, remove from the back.
 *
 * Pin counting:
 *   A page with pin_count > 0 is "in use" and cannot be evicted.
 *   Callers must call unpin_page() when done, or they'll exhaust the pool.
 *
 * Thread safety: a single mutex guards all operations.
 */

class BufferPool
{
    private:
        // Find an available frame index. Returns -1 if all frames are pinned.
        // Evicts the LRU unpinned page if no free frames exist.
        int evictOrFreeFrame();
    
        // Write a dirty frame back to disk
        void flushFrame(size_t frameId);
    
        // --- LRU bookkeeping ---
        // lruList: front = most recently used, back = least recently used
        // Only unpinned pages participate in LRU eviction.
        std::list<page_id_t> lruList;
        std::unordered_map<page_id_t, std::list<page_id_t>::iterator> lruMap;
    
        void lruTouch(page_id_t pageId);   // move to front
        void lruRemove(page_id_t pageId);  // remove entirely
        void lruInsert(page_id_t pageId);  // insert at front
    
        // --- Core data ---
        size_t poolSize;
        std::vector<Page> frames; // the actual page frames
        std::vector<int> freeList; // indices of unused frames
        std::unordered_map<page_id_t, size_t> pageTable; // page_id → frame index
    
        diskManager* diskMgr;   // not owned
        mutable mutex latch; 
    
    public:
        /**
        *pool_size  Number of page frames to hold in memory
        *disk_mgr   Pointer to the disk manager (not owned)
        */ 
       BufferPool(size_t poolSize, diskManager* diskMgr);
       ~BufferPool();

       //Non-copyable
       BufferPool(const BufferPool&) = delete;
       BufferPool operator=(const BufferPool&) = delete;
 
        /**
         * Fetch a page into the buffer pool. If it's already cached, return it.
         * If not, evict an LRU page (if needed) and load from disk.
         *
         * The returned page has its pin_count incremented — YOU MUST CALL
         * unpin_page() when done or the frame will never be reclaimable.
         *
         * Returns nullptr if no frame is available (all pinned).
         */
        Page* findPage(page_id_t pageId);

        /**
         * Allocate a brand-new page (via DiskManager::allocate_page),
         * load it into a frame, and return it pinned.
         *
         * Returns nullptr if no frame is available.
         */
        Page* newPage(page_id_t* PageIdOut);

        /**
         * Unpin a page — decrement its pin count. If is_dirty is true,
         * mark the page dirty so it gets written back on eviction.
         *
         * Returns false if the page isn't in the pool or wasn't pinned.
         */
        bool unpinPage(page_id_t page_id, bool is_dirty);

        
        /**
         * Immediately flush a specific page to disk (regardless of dirty flag).
         * Does NOT unpin or evict it.
         */
        bool flushPage(page_id_t pageId);

        /**
         * Flush all dirty pages to disk. Useful for clean shutdown.
         */
        void flushAll();

        /**
         * Delete a page from the pool and free its frame.
         * Fails (returns false) if the page is still pinned.
         */
        bool deletePage(page_id_t PageId);
    
        // Diagnostics
        size_t pSize() const
        {
            return poolSize;
        }

        size_t freeFrames() const;
};