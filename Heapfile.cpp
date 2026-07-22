#include "HeapFile.h"

using namespace std;
RID HeapFile::insertTuple(const vector<char>& data) {
    uint16_t len = static_cast<uint16_t>(data.size());

    // Try the last page first — most inserts go to the most recent page
    if (!pageIds_.empty()) 
    {
        page_id_t lastPid = pageIds_.back();
        Page* p = pool_->findPage(lastPid);
        HeapPage heap(p);

        if (heap.canFit(len)) 
        {
            slot_id_t slotId = heap.insertTuple(data.data(), len);
            pool_->unpinPage(lastPid, true);
            return { lastPid, slotId };
        }
        pool_->unpinPage(lastPid, false);
    }

    // No existing page has room — allocate a new one
    page_id_t newPid;
    Page* p = pool_->newPage(&newPid);
    if (!p) throw runtime_error("HeapFile::insertTuple — buffer pool exhausted");

    HeapPage heap(p);
    heap.init();

    slot_id_t slotId = heap.insertTuple(data.data(), len);
    pool_->unpinPage(newPid, true);

    if (slotId == INVALID_SLOT_ID) 
    {
        // Tuple is larger than a full empty page — can't store it
        throw runtime_error("HeapFile::insertTuple — tuple too large for a page");
    }

    pageIds_.push_back(newPid);
    return { newPid, slotId };
}

bool HeapFile::getTuple(RID rid, vector<char>& outData) {
    Page* p = pool_->findPage(rid.pageId);
    HeapPage heap(p);

    uint16_t len = 0;
    const char* data = heap.getTuple(rid.slotId, len);

    if (!data) {
        pool_->unpinPage(rid.pageId, false);
        return false;
    }

    outData.assign(data, data + len);
    pool_->unpinPage(rid.pageId, false);
    return true;
}

bool HeapFile::deleteTuple(RID rid) {
    Page* p = pool_->findPage(rid.pageId);
    HeapPage heap(p);
    bool ok = heap.deleteTuple(rid.slotId);
    pool_->unpinPage(rid.pageId, ok);
    return ok;
}

void HeapFile::scanAll(const function<void(const RID&, const vector<char>&)>& fn) {
    for (page_id_t pid : pageIds_) {
        Page* p = pool_->findPage(pid);
        HeapPage heap(p);

        uint16_t n = heap.numSlots();
        for (slot_id_t s = 0; s < static_cast<slot_id_t>(n); ++s) {
            uint16_t len = 0;
            const char* data = heap.getTuple(s, len);
            if (!data) continue; // tombstone — skip

            vector<char> buf(data, data + len);
            fn({ pid, s }, buf);
        }

        pool_->unpinPage(pid, false);
    }
}