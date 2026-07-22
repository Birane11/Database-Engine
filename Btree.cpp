#include "Btree.h"
#include <vector>
#include <stdexcept>

using namespace std;

BTree::BTree(BufferPool* pool, page_id_t rootPId) : pool(pool), rootPid(rootPId)
{
    if(rootPId == INVALID_PAGE_ID)
    {
        page_id_t pid;
        Page* p = pool->newPage(&pid);
        if(!p) throw runtime_error("BTree: cannot allocate root");
        BtreePage root(p);
        root.init(NODE_LEAF, INVALID_PAGE_ID);
        pool->unpinPage(pid, true);
        rootPid = pid;
    }
}

page_id_t BTree::findLeaf(key_t key)
{
       page_id_t pid = rootPid;
       while(true)
       {
           Page* p = find(pid);
           BtreePage node(p);
           if(node.isLeaf())
           {
               unpin(pid, false);
               return pid;
           }
           page_id_t child = node.findChild(key);
           unpin(pid, false);
           pid = child;
       } 
}

val_t BTree::search(key_t key)
{
    page_id_t pid = findLeaf(key);
    Page* p = find(pid);
    BtreePage leaf(p);
    uint16_t idx = leaf.lower_bound(key);
    val_t result = -1;
    if(idx < leaf.numKeys() && leaf.getKey(idx) == key)
    {
        result = leaf.getVal(idx);
    }
    unpin(pid, false);
    return result;

}

void BTree::rangeScan(key_t lo, key_t hi, vector<val_t>& results) {
    page_id_t pid = findLeaf(lo);
    while (pid != INVALID_PAGE_ID) {
        Page* p = find(pid);
        BtreePage leaf(p);
        uint16_t start = leaf.lower_bound(lo);
        bool done = false;
        for (uint16_t i = start; i < leaf.numKeys(); ++i) {
            if (leaf.getKey(i) > hi) 
            {
                done = true; 
                break; 
            }
            results.push_back(leaf.getVal(i));
        }
        page_id_t next = leaf.nextLeaf();
        unpin(pid, false);
        if (done) break;
        pid = next;
    }
}

void BTree::insert(key_t key, val_t value) {
    page_id_t pid = findLeaf(key);
    Page* p = find(pid);
    BtreePage leaf(p);
    if (!leaf.isFull()) 
    {
        uint16_t idx = leaf.lower_bound(key);
        leaf.insertCell(idx, key, value);
        unpin(pid, true);
    } 
    else 
    {
        unpin(pid, false);
        splitLeaf(pid, key, value);
    }
}

void BTree::splitLeaf(page_id_t pid, key_t key, val_t value) {
    Page* lp = find(pid);
    BtreePage left(lp);
 
    // Insert into overflow slot
    uint16_t idx = left.lower_bound(key);
    left.insertCell(idx, key, value);   // now MAX_KEYS+1 cells
 
    uint16_t total = left.numKeys();
    uint16_t left_cnt = total / 2;
    uint16_t right_cnt = total - left_cnt;
 
    // Allocate right leaf
    page_id_t rpid;
    Page* rp = pool->newPage(&rpid);
    if (!rp) throw std::runtime_error("BTree: split alloc failed");
    BtreePage right(rp);
    right.init(NODE_LEAF, left.parentId());
 
    // Copy right half
    for (uint16_t i = 0; i < right_cnt; ++i) {
        right.setKey(i, left.getKey(left_cnt + i));
        right.setVal(i, left.getVal(left_cnt + i));
    }
    right.setNumKeys(right_cnt);
 
    // Truncate left
    left.setNumKeys(left_cnt);
 
    // Fix leaf chain
    right.setNextLeaf(left.nextLeaf());
    left.setNextLeaf(rpid);
 
    key_t push_up      = right.getKey(0);
    page_id_t par      = left.parentId();
 
    unpin(pid,  true);
    unpin(rpid, true);
 
    if (par == INVALID_PAGE_ID)
    {
        createNewRoot(push_up, pid, rpid);
    }
    else
    {
        insertIntoInternal(par, push_up, rpid);
    }
}

void BTree::insertIntoInternal(page_id_t pid, key_t key, page_id_t right_child) {
    Page* p = find(pid);
    BtreePage node(p);
    if (!node.isFull()) 
    {
        uint16_t idx = node.lower_bound(key);
        node.insertCell(idx, key, right_child);
        unpin(pid, true);
    } 
    else 
    {
        unpin(pid, false);
        splitInternal(pid, key, right_child);
    }
}

void BTree::splitInternal(page_id_t pid, key_t key, page_id_t right_child) {
    Page* lp = find(pid);
    BtreePage left(lp);
 
    // Insert into overflow slot
    uint16_t idx = left.lower_bound(key);
    left.insertCell(idx, key, right_child);
 
    uint16_t total   = left.numKeys();
    uint16_t mid_idx = total / 2;
    key_t    mid_key = left.getKey(mid_idx);
 
    // Allocate right internal node
    page_id_t rpid;
    Page* rp = pool->newPage(&rpid);
    if (!rp) throw std::runtime_error("BTree: split alloc failed");
    BtreePage right(rp);
    right.init(NODE_INTERNAL, left.parentId());
 
    // Right node gets keys after mid; its left_child = mid's right child
    page_id_t mid_right = left.getVal(mid_idx);
    right.setLeftChild(mid_right);
 
    uint16_t right_cnt = total - mid_idx - 1;
    for (uint16_t i = 0; i < right_cnt; ++i) 
    {
        right.setKey(i, left.getKey(mid_idx + 1 + i));
        right.setVal(i, left.getVal(mid_idx + 1 + i));
    }
    right.setNumKeys(right_cnt);
 
    // Truncate left (drop mid and everything after)
    left.setNumKeys(mid_idx);
 
    page_id_t par = left.parentId();
 
    // Update parent pointers of right node's children
    // right's left_child
    {
        Page* cp = find(mid_right);
        BtreePage(cp).setParentId(rpid);
        unpin(mid_right, true);
    }
    for (uint16_t i = 0; i < right_cnt; ++i) 
    {
        page_id_t cpid = right.getVal(i);
        Page* cp = find(cpid);
        BtreePage(cp).setParentId(rpid);
        unpin(cpid, true);
    }
 
    unpin(pid,  true);
    unpin(rpid, true);
 
    if (par == INVALID_PAGE_ID)
    {
        createNewRoot(mid_key, pid, rpid);
    }
    else
    {
        insertIntoInternal(par, mid_key, rpid);
    }
}

void BTree::createNewRoot(key_t key, page_id_t left_pid, page_id_t right_pid) {
    page_id_t rpid;
    Page* p = pool->newPage(&rpid);
    if (!p) throw std::runtime_error("BTree: new root alloc failed");
    BtreePage root(p);
    root.init(NODE_INTERNAL, INVALID_PAGE_ID);
 
    // left_child = left_pid, cell[0] = (key, right_pid)
    root.setLeftChild(left_pid);
    root.insertCell(0, key, right_pid);
 
    // Update children's parent pointers
    Page* lp = find(left_pid);
    BtreePage(lp).setParentId(rpid);
    unpin(left_pid, true);
 
    Page* rp = find(right_pid);
    BtreePage(rp).setParentId(rpid);
    unpin(right_pid, true);
 
    unpin(rpid, true);
    rootPid = rpid;
}
 
