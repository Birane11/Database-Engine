#pragma once

#include "Operator.h"
#include "AST.h"
#include <memory>
#include <stdexcept>

/**
 * ProjectionOperator
 *
 * The top of every SELECT query plan. Takes the full-width rows
 * produced by its child and keeps only the requested columns, in the
 * order they were requested.
 *
 * SELECT * → columns == {"*"} → pass every column through unchanged.
 * SELECT name, age → only those two columns, in that order.
 */
class ProjectionOperator : public Operator {
public:
    ProjectionOperator(std::unique_ptr<Operator> child,
                        const vector<std::string>& columns,
                        const vector<ColumnDef>& schema)
        : child_(move(child))
    {
        if (columns.size() == 1 && columns[0] == "*") 
        {
            // Pass through every column, in schema order
            for (size_t i = 0; i < schema.size(); ++i) {
                indices_.push_back(static_cast<int>(i));
            }
            return;
        }

        // Map each requested column name to its index in the schema
        for (const auto& col : columns) 
        {
            int idx = -1;
            for (size_t i = 0; i < schema.size(); ++i) 
            {
                if (schema[i].name == col) { idx = static_cast<int>(i); break; }
            }
            if (idx < 0) 
            {
                throw runtime_error("ProjectionOperator: unknown column '" + col + "'");
            }
            indices_.push_back(idx);
        }
    }

    void init() override 
    {
        child_->init();
    }

    bool next(std::vector<std::string>& outRow) override 
    {
        std::vector<std::string> row;
        if (!child_->next(row)) return false;

        outRow.clear();
        outRow.reserve(indices_.size());
        for (int idx : indices_) 
        {
            outRow.push_back(row[idx]);
        }
        return true;
    }

    void close() override 
    {
        child_->close();
    }

private:
    unique_ptr<Operator> child_;
    vector<int> indices_;  // schema indices to keep, in output order
};