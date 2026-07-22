#include "bufferPool.h"
#include <stdexcept>
#include <algorithm>

BufferPool::BufferPool(size_t poolSize, diskManager* diskMgr)
    : poolSize(poolSize), frames(poolSize), diskMgr(diskMgr)
{
    //All frames start free
    freeList.reserve(poolSize);
    for(int i = static_cast<int>(poolSize) - 1; i >= 0; --i)
    {
        freeList.push_back(i);
    }
}

BufferPool::~BufferPool()
{
    flushAll();
}

void BufferPool::lruTouch(page_id_t pageId)
{
    auto it = lruMap.find(pageId);
    if(it != lruMap.end())
    {
        lruList.erase(it->second);
        lruList.push_front(pageId);
        it->second = lruList.begin();
    }
}

void BufferPool::lruInsert(page_id_t pageId)
{
    lruList.push_front(pageId);
    lruMap[pageId] = lruList.begin();
}

void BufferPool::lruRemove(page_id_t pageId)
{
    auto it = lruMap.find(pageId);
    if(it != lruMap.end())
    {
        lruList.erase(it->second);
        lruMap.erase(it);
    }
}

int BufferPool::evictOrFreeFrame()
{
    //Prefer a truly free frame first
    if(!freeList.empty())
    {
        int frameId = freeList.back();
        freeList.pop_back();
        return frameId;
    }

    //walk LRU from back looking for an upinned page
    for(auto it = lruList.rbegin(); it != lruList.rend(); ++it)
    {
        page_id_t victimId = *it;
        size_t frameId = pageTable.at(victimId);
        Page& victim = frames[frameId];

        if(victim.pinCount() > 0) continue;  

       //Flush if dirty before evicting
       if(victim.isDirty())
       {
            flushFrame(frameId);
       }

       //Remove all bookkeeping for the victim 
       pageTable.erase(victimId);
       lruRemove(victimId);
       victim.reset();

       return static_cast<int>(frameId);
    }

    return -1; //All frames are pinned, pool is exhausted
}

void BufferPool::flushFrame(size_t frameId)
{
    Page& page = frames[frameId];
    diskMgr->writePage(page.pageId(), page.data());
    page.setDirty(false);
}

Page* BufferPool::findPage(page_id_t pageId)
{
    scoped_lock lock(latch);

    //cache hit
    auto it = pageTable.find(pageId);
    if(it != pageTable.end())
    {
        size_t frameId = it->second;
        frames[frameId].pin();
        lruTouch(pageId);
        
        return &frames[frameId];
    }

    //cache miss, need a frame
    int frameId = evictOrFreeFrame();
    if(frameId < 0) return nullptr; // pool exhausted

    //Load from disk into the frame
    Page& frame = frames[frameId];
    diskMgr->readPage(pageId, frame.data());
    frame.setPageId(pageId);
    frame.setDirty(false);
    frame.pin();

    pageTable[pageId] = static_cast<size_t>(frameId);
    lruInsert(pageId);

    return &frame;
}

Page* BufferPool::newPage(page_id_t* pageIdOut)
{
    scoped_lock lock(latch);

    int frameId = evictOrFreeFrame();
    if(frameId < 0) return nullptr;

    page_id_t newId = diskMgr->allocatePage();
    *pageIdOut = newId;

    Page& frame = frames[frameId];
    frame.reset();
    frame.setPageId(newId);
    frame.setDirty(true); //brand new
    frame.pin();

    pageTable[newId] = static_cast<size_t>(frameId);
    lruInsert(newId);

    return &frame;
}

bool BufferPool::unpinPage(page_id_t pageId, bool isDirty)
{
    scoped_lock lock(latch);

    auto it = pageTable.find(pageId);
    if(it == pageTable.end()) return false;

    Page& frame = frames[it->second];
    if(frame.pinCount() == 0) return false;

    frame.unpin();
    if(isDirty) frame.setDirty(true);

    //if now unpinned, it becomes eligible for LRU eviction
    if(frame.pinCount() == 0)
    {
        lruTouch(pageId); //move to front, most recently unpinned
    }

    return true;
}

bool BufferPool::flushPage(page_id_t pageId)
{
    scoped_lock(latch);

    auto it = pageTable.find(pageId);
    if(it == pageTable.end()) return false;

    flushFrame(it->second);
    return true;
}

void BufferPool::flushAll()
{
    scoped_lock(latch);
    for(auto& [pageId, frameId] : pageTable)
    {
        if(frames[frameId].isDirty())
        {
            flushFrame(frameId);
        }
    }
}

bool BufferPool::deletePage(page_id_t pageId)
{
    scoped_lock(latch);

    auto it = pageTable.find(pageId);
    if(it == pageTable.end()) return true; //already not in pool

    size_t frameId = it->second;
    if(frames[frameId].pinCount() > 0) return true; //still in use

    lruRemove(pageId);
    pageTable.erase(it);
    frames[frameId].reset();
    freeList.push_back(static_cast<int>(frameId));
    return true;
}

size_t BufferPool::freeFrames() const
{
    scoped_lock(latch);
    return freeList.size();
}
