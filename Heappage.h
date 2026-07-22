#pragma once

#include <cstdint>
#include <cstring>
#include <cassert>
#include "page.h"

// ── Header layout (first 4 bytes) ─────────────────────────────────────────────
// [0-1] numSlots          uint16_t — number of slots in the directory
// [2-3] freeSpaceOffset   uint16_t — byte offset where free space ENDS
//                                     (i.e. where record data currently starts,
//                                      counting from the front of the page)
static constexpr uint32_t HEAP_HEADER_SIZE = 4;

// ── Slot directory entry (4 bytes) ────────────────────────────────────────────
// [offset: uint16_t][length: uint16_t]
// length == 0 means the slot is a tombstone (deleted)
static constexpr uint32_t SLOT_SIZE = 4;

using slot_id_t = int32_t;
static constexpr slot_id_t INVALID_SLOT_ID = -1;

/**
 * HeapPage
 *
 * A slotted page: the standard layout for storing variable-length records.
 *
 *   [header][slot0][slot1]...[slotN]   ← grows rightward (toward higher addrs)
 *   ............ free space ............
 *   [recordN]...[record1][record0]     ← grows leftward (toward lower addrs)
 *
 * `freeSpaceOffset` marks the boundary: everything at offset >= freeSpaceOffset
 * is record data, everything below is header + slot directory + free space.
 *
 * A slot's (offset, length) points directly into the record data region.
 * Deleting a tuple just sets length = 0 (tombstone) — no compaction.
 */
class HeapPage {
public:
    explicit HeapPage(Page* page) : page_(page) 
    { 
        assert(page); 
    }

    // ── Header accessors ─────────────────────────────────────────────────────

    uint16_t numSlots() const 
    {
        return *reinterpret_cast<const uint16_t*>(byte(0));
    }

    uint16_t freeSpaceOffset() const 
    {
        return *reinterpret_cast<const uint16_t*>(byte(2));
    }

    void setNumSlots(uint16_t n) 
    {
        *reinterpret_cast<uint16_t*>(byteMut(0)) = n;
        dirty();
    }

    void setFreeSpaceOffset(uint16_t off) 
    {
        *reinterpret_cast<uint16_t*>(byteMut(2)) = off;
        dirty();
    }

    void init() 
    {
        memset(page_->data(), 0, PAGE_SIZE);
        setNumSlots(0);
        setFreeSpaceOffset(static_cast<uint16_t>(PAGE_SIZE));
    }

    // ── Slot directory ────────────────────────────────────────────────────────

    uint16_t slotOffset(slot_id_t slotId) const 
    {
        return *reinterpret_cast<const uint16_t*>(slotPtr(slotId));
    }

    uint16_t slotLength(slot_id_t slotId) const 
    {
        return *reinterpret_cast<const uint16_t*>(slotPtr(slotId) + 2);
    }

    bool isDeleted(slot_id_t slotId) const 
    {
        return slotLength(slotId) == 0;
    }

    // ── Capacity check ───────────────────────────────────────────────────────

    /**
     * How many free bytes remain between the end of the slot directory
     * and the start of record data.
     */
    uint16_t freeSpace() const 
    {
        uint16_t slotDirEnd = static_cast<uint16_t>(HEAP_HEADER_SIZE + numSlots() * SLOT_SIZE);
        return freeSpaceOffset() - slotDirEnd;
    }

    /**
     * Would inserting `len` bytes fit? Accounts for the new slot entry too.
     */
    bool canFit(uint16_t len) const 
    {
        return freeSpace() >= len + SLOT_SIZE;
    }

    // ── Tuple operations ─────────────────────────────────────────────────────

    /**
     * Insert `len` bytes of tuple data. Returns the new slot_id,
     * or INVALID_SLOT_ID if there isn't enough free space.
     */
    slot_id_t insertTuple(const char* data, uint16_t len) 
    {
        if (!canFit(len)) return INVALID_SLOT_ID;

        uint16_t newOffset = static_cast<uint16_t>(freeSpaceOffset() - len);
        memcpy(page_->data() + newOffset, data, len);

        slot_id_t slotId = static_cast<slot_id_t>(numSlots());
        setSlot(slotId, newOffset, len);
        setNumSlots(static_cast<uint16_t>(numSlots() + 1));
        setFreeSpaceOffset(newOffset);

        dirty();
        return slotId;
    }

    /**
     * Get a pointer to tuple data for `slotId` and its length via `outLen`.
     * Returns nullptr if the slot is deleted or out of range.
     */
    const char* getTuple(slot_id_t slotId, uint16_t& outLen) const 
    {
        if (slotId < 0 || slotId >= static_cast<slot_id_t>(numSlots())) return nullptr;
        uint16_t len = slotLength(slotId);
        if (len == 0) return nullptr; // tombstone
        outLen = len;
        return page_->data() + slotOffset(slotId);
    }

    /**
     * Mark a slot as deleted (tombstone). Space is not reclaimed.
     * Returns false if slotId is out of range or already deleted.
     */
    bool deleteTuple(slot_id_t slotId) 
    {
        if (slotId < 0 || slotId >= static_cast<slot_id_t>(numSlots())) return false;
        if (isDeleted(slotId)) return false;
        setSlot(slotId, slotOffset(slotId), 0); // length=0 marks tombstone
        dirty();
        return true;
    }

    Page* page() 
    {
        return page_; 
    }

private:
    const char* byte(int off) const 
    {
        return page_->data() + off; 
    }
    char* byteMut(int off)          
    { 
        return page_->data() + off; 
    }

    const char* slotPtr(slot_id_t slotId) const 
    {
        return page_->data() + HEAP_HEADER_SIZE + slotId * SLOT_SIZE;
    }
    char* slotPtrMut(slot_id_t slotId) 
    {
        return page_->data() + HEAP_HEADER_SIZE + slotId * SLOT_SIZE;
    }

    void setSlot(slot_id_t slotId, uint16_t offset, uint16_t length) 
    {
        char* p = slotPtrMut(slotId);
        *reinterpret_cast<uint16_t*>(p)     = offset;
        *reinterpret_cast<uint16_t*>(p + 2) = length;
    }

    void dirty() 
    {
        page_->setDirty(true); 
    }

    Page* page_;
};