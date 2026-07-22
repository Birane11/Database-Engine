#pragma once

#include <vector>
#include <string>

/**
 * Operator — the Volcano/iterator model interface
 *
 * Every step of query execution (scanning, filtering, projecting) is
 * an Operator. Operators are composed into a tree; data flows upward
 * one row at a time via next().
 *
 *   ProjectionOperator
 *         │
 *   FilterOperator
 *         │
 *   SeqScanOperator
 *
 * Usage:
 *   op->init();
 *   std::vector<std::string> row;
 *   while (op->next(row)) {
 *       // do something with row
 *   }
 *   op->close();
 *
 * Each row is represented as a vector<string> — one string per output
 * column, in order. This keeps the executor simple: no type-specific
 * branching needed once a row leaves a SeqScanOperator (which is the
 * only place raw bytes get deserialized via Tuple::deserialize).
 */
class Operator {
public:
    virtual ~Operator() = default;

    // Reset/prepare the operator to start producing rows
    virtual void init() = 0;

    // Produce the next row into `outRow`. Returns false when exhausted.
    virtual bool next(std::vector<std::string>& outRow) = 0;

    // Release any resources (unpin pages, etc.)
    virtual void close() = 0;
};