#pragma once
 
#include "BtreePage.h"
#include "bufferPool.h"
 
/**
 * BTree
 *
 * A B+ tree index. Keys are int32_t, values are int32_t 
 * All nodes live in the BufferPool — no raw disk I/O here.
 *
 * Operations:
 *   insert(key, value)  — insert a key/value pair
 *   search(key)         — find exact key, return value or -1
 *   rangeScan(lo, hi)  — return all values where lo <= key <= hi
 *
 * Invariants maintained:
 *   - Every leaf node has between ceil(MAX_KEYS/2) and MAX_KEYS keys
 *     (except the root which can have as few as 1)
 *   - All leaf nodes are linked via nextLeaf pointers
 *   - Internal nodes have numKeys+1 children
 *   - Tree grows upward — when root splits, a new root is created
 */
class BTree {
    private:
    // ── Internal helpers ─────────────────────────────────────────────────────
 
    // Walk from root to the correct leaf for `key`
    page_id_t findLeaf(key_t key);
 
    // Insert into a leaf that has room
    void insertIntoLeaf(BtreePage& leaf, page_id_t leaf_pid, key_t key, val_t value);
 
    // Split a full leaf and push the middle key up
    void splitLeaf(page_id_t leaf_pid, key_t key, val_t value);
 
    // Insert a key + right-child pointer into an internal node
    void insertIntoInternal(page_id_t internal_pid, key_t key, page_id_t right_child_pid);
 
    // Split a full internal node
    void splitInternal(page_id_t internal_pid, key_t key, page_id_t right_child_pid);
 
    // Create a new root with two children
    void createNewRoot(key_t key, page_id_t left_pid, page_id_t right_pid);
 
    // Convenience: fetch a page and wrap in BtreePage
    // Caller must unpin when done
    Page* find(page_id_t pid) 
    { 
        return pool->findPage(pid);
    }
    void unpin(page_id_t pid, bool dirty) 
    { 
        pool->unpinPage(pid, dirty); 
    }
 
    BufferPool* pool;
    page_id_t   rootPid;

    public:
        /**
         * BufferPool to allocate/fetch pages from
         * Page id of the root node. Pass INVALID_PAGE_ID to create a brand new tree.
         */
        BTree(BufferPool* pool, page_id_t rootPid = INVALID_PAGE_ID);
    
        /**
         * Insert key/value. Duplicate keys are allowed (same key, different value).
         */
        void insert(key_t key, val_t value);
    
        /**
         * Search for an exact key. Returns the value, or -1 if not found.
         * If duplicate keys exist, returns the first one found.
         */
        val_t search(key_t key);
    
        /**
         * Range scan: collect all values where lo <= key <= hi.
         * Results are appended to `results` in key order.
         */
        void rangeScan(key_t lo, key_t hi,vector<val_t>& results);
    
        // The page id of the root (needed to persist the tree across restarts)
        page_id_t rootPageId() const 
        { 
            return rootPid; 
        }
};