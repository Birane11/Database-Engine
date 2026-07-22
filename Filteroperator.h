#pragma once

#include "Operator.h"
#include "AST.h"
#include <memory>
#include <stdexcept>

/**
 * FilterOperator
 *
 * Wraps a child operator and only passes through rows where the WHERE
 * condition evaluates true. Pulls from the child repeatedly until a
 * matching row is found (or the child is exhausted).
 *
 * Comparison rules:
 *   - INT columns:  compare as integers (so "9" < "10" correctly)
 *   - TEXT columns: compare as strings (lexicographic)
 *
 * The schema is the CHILD's output schema — for FilterOperator that's
 * always the full table schema, since Filter sits directly above
 * SeqScan and below Projection.
 */
class FilterOperator : public Operator {
public:
    FilterOperator(unique_ptr<Operator> child, const Condition& cond, const vector<ColumnDef>& schema)
        : child_(std::move(child)), cond_(cond), schema_(schema)
    {
        // Find the index of the WHERE column in the schema
        colIndex_ = -1;
        for (size_t i = 0; i < schema_.size(); ++i) 
        {
            if (schema_[i].name == cond_.column) 
            {
                colIndex_ = static_cast<int>(i);
                break;
            }
        }
        if (colIndex_ < 0) 
        {
            throw runtime_error("FilterOperator: unknown column '" + cond_.column + "'");
        }
    }

    void init() override 
    {
        child_->init();
    }

    bool next(vector<string>& outRow) override 
    {
        vector<string> row;
        while (child_->next(row)) {
            if (matches(row)) {
                outRow = row;
                return true;
            }
        }
        return false;
    }

    void close() override 
    {
        child_->close();
    }

private:
    bool matches(const vector<string>& row) const {
        const string& lhs = row[colIndex_];
        const string& rhs = cond_.value;
        DataType type = schema_[colIndex_].type;

        if (type == DataType::INT) {
            int l = stoi(lhs);
            int r = stoi(rhs);
            switch (cond_.op) {
                case OpType::EQ:  return l == r;
                case OpType::NEQ: return l != r;
                case OpType::LT:  return l <  r;
                case OpType::GT:  return l >  r;
                case OpType::LTE: return l <= r;
                case OpType::GTE: return l >= r;
            }
        } 
        else 
        { // TEXT — lexicographic comparison
            switch (cond_.op) 
            {
                case OpType::EQ:  return lhs == rhs;
                case OpType::NEQ: return lhs != rhs;
                case OpType::LT:  return lhs <  rhs;
                case OpType::GT:  return lhs >  rhs;
                case OpType::LTE: return lhs <= rhs;
                case OpType::GTE: return lhs >= rhs;
            }
        }
        return false; // unreachable
    }

    std::unique_ptr<Operator> child_;
    Condition cond_;
    std::vector<ColumnDef> schema_;
    int colIndex_;
};