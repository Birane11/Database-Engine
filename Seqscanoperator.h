#pragma once

#include "Operator.h"
#include "HeapFile.h"
#include "Tuple.h"
#include "AST.h"

/**
 * SeqScanOperator
 *
 * The leaf of every query plan. Reads every non-deleted tuple from a
 * HeapFile, deserializes it according to the table's schema, and
 * produces it as a vector<string> row.
 *
 * This is the only operator that touches raw bytes / pages directly —
 * everything above it in the tree works with vector<string> rows.
 *
 * Implementation note: HeapFile::scanAll is callback-based (it fetches
 * and unpins pages internally). We call it once in init() and buffer
 * all rows in memory, then next() simply pops from that buffer. For a
 * toy engine this is fine; a production engine would keep a live page
 * cursor instead.
 */
class SeqScanOperator : public Operator 
{
public:
    SeqScanOperator(HeapFile* heapFile, const vector<ColumnDef>& schema) : heapFile_(heapFile), schema_(schema), pos_(0) {}

    void init() override {
        rows_.clear();
        pos_ = 0;
        heapFile_->scanAll([&](const RID&, const std::vector<char>& data) 
        {rows_.push_back(Tuple::deserialize(data.data(), data.size(), schema_));
        });
    }

    bool next(vector<string>& outRow) override {
        if (pos_ >= rows_.size()) return false;
        outRow = rows_[pos_++];
        return true;
    }

    void close() override {
        rows_.clear();
        pos_ = 0;
    }

private:
    HeapFile* heapFile_;
    vector<ColumnDef> schema_;
    vector<vector<string>> rows_;
    size_t pos_;
};