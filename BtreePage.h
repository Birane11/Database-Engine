#pragma once

#include <cstdint>
#include <cstring>
#include <cassert>
#include "page.h"

using namespace std;

static constexpr uint8_t NODE_INTERNAL = 1;
static const uint8_t NODE_LEAF = 2;

// Header layout (first 16 bytes):
// [0]    node_type    uint8_t
// [1-2]  num_keys     uint16_t
// [3-6]  parent_id   int32_t
// [7-10] next_leaf    int32_t
// [11-14] left_child  int32_t  (internal nodes: leftmost child page_id)
// [15]   reserved
static constexpr uint32_t HEADER_SIZE = 16;
static constexpr uint32_t CELL_SIZE = 8;
static constexpr uint32_t KEY_SIZE = 4;

//Normal capacity and split threshold 
static constexpr uint32_t CAPACITY = (PAGE_SIZE - HEADER_SIZE) / CELL_SIZE;
static constexpr uint32_t MAX_KEYS = CAPACITY - 2; // -1 overflow, -1 safety

using key_t = int32_t;
using val_t = int32_t;

class BtreePage
{
    private:
        Page* page_;

        const char* byte(int off) const
        {
            return page_->data() + off;
        }
        char* byteMut(int off)
        {
            return page_->data() + off;
        }
        const char* cell(uint16_t i) const 
        {
            return page_->data() + HEADER_SIZE + i * CELL_SIZE;
        }
        char* cellMut(uint16_t i)
        {
            return page_->data() + HEADER_SIZE + i*CELL_SIZE;
        }
        void dirty()
        {
            page_->setDirty(true);
        }
    
    public:
        explicit BtreePage(Page* page) : page_(page)
        {
            assert(page);
        }

        uint8_t nodeType() const 
        {
            return *byte(0);
        }
        uint16_t numKeys() const
        {
            return *reinterpret_cast<const uint16_t*>(byte(1));
        }
        page_id_t parentId() const 
        {
            return  *reinterpret_cast<const int32_t*>(byte(3));
        }
        page_id_t nextLeaf() const
        {
            return  *reinterpret_cast<const int32_t*>(byte(7));
        }
        page_id_t leftChild() const
        {
            return  *reinterpret_cast<const uint32_t*>(byte(11));
        }

        bool isLeaf() const
        {
            return nodeType() == NODE_LEAF;
        }
        bool isInternal() const
        {
            return nodeType() == NODE_INTERNAL;
        }
        bool isFull() const
        {
            return numKeys() >= MAX_KEYS;
        }

        void setNodeType(uint8_t t)
        {
            *byteMut(0) = t;
            dirty();
        }
        void setNumKeys(uint16_t n)
        {
            *reinterpret_cast<uint16_t*>(byteMut(1)) = n;
            dirty();
        }
        void setParentId(page_id_t p)
        {
            *reinterpret_cast<int32_t*>(byteMut(3)) = p;
            dirty();
        }
        void setNextLeaf(page_id_t p)
        {
            *reinterpret_cast<int32_t*>(byteMut(7)) = p;
            dirty();
        }
        void setLeftChild(page_id_t p)
        {
            *reinterpret_cast<int32_t*>(byteMut(11)) = p;
            dirty();
        }
        void init(uint8_t type, page_id_t parent)
        {
            memset(page_->data(), 0, PAGE_SIZE);
            setNodeType(type);
            setNumKeys(0);
            setParentId(parent);
            setNextLeaf(INVALID_PAGE_ID);
            setLeftChild(INVALID_PAGE_ID);
        }

        key_t getKey(uint16_t i) const
        {
            return *reinterpret_cast<const int32_t*>(cell(i));
        }
        val_t getVal(uint16_t i) const
        {
            return *reinterpret_cast<const int32_t*>(cell(i) + KEY_SIZE);
        }
        void setKey(uint16_t i, key_t k)
        {
            *reinterpret_cast<int32_t*>(cellMut(i)) = k;
            dirty();
        }
        void setVal(uint16_t i, val_t v)
        {
            *reinterpret_cast<uint32_t*>(cellMut(i) + KEY_SIZE) = v;
        }

        void insertCell(uint16_t idx, key_t key, val_t val) 
        {
        uint16_t n = numKeys();
        assert(n < CAPACITY);
        if (idx < n)
        {
            memmove(cellMut(idx+1), cell(idx), (n-idx)*CELL_SIZE);
        }
        setKey(idx, key);
        setVal(idx, val);
        setNumKeys(n + 1);
        }

        void removeCell(uint16_t idx)
        {
            uint16_t n = numKeys();
            assert(idx < n);
            if (idx < n-1)
            {
               memmove(cellMut(idx), cell(idx+1), (n-1-idx)*CELL_SIZE);
            }
            setNumKeys(n - 1);
        }

        uint16_t lower_bound(key_t searchKey) const 
        {
        uint16_t lo = 0, hi = numKeys();
        while (lo < hi) 
        {
            uint16_t mid = lo + (hi - lo) / 2;
            if(getKey(mid) < searchKey) 
            {
                lo = mid + 1;
            }
            else
            {
                hi = mid;
            }
        }
        return lo;
    }

    // For internal nodes: which child page to follow for search_key
    // Layout: left_child | key[0],right[0] | key[1],right[1] | ...
    // If search_key < key[0] → left_child
    // If key[i-1] <= search_key < key[i] → right[i-1]
    // If search_key >= key[n-1] → right[n-1]
    page_id_t findChild(key_t search_key) const 
    {
        assert(isInternal());
        uint16_t n = numKeys();
        for (uint16_t i = 0; i < n; ++i) {
            if (search_key < getKey(i))
                return (i == 0) ? leftChild() : getVal(i - 1);
        }
        // >= all keys → rightmost child
        return (n == 0) ? leftChild() : getVal(n - 1);
    }

    Page* page()
    {
        return page_;
    }
};