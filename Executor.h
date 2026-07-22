#pragma once

#include <vector>
#include <string>
#include "AST.h"
#include "Catalog.h"

/**
 * QueryResult
 *
 * Uniform return type for Executor::execute, regardless of statement
 * type. SELECT populates `columnNames` and `rows`. CREATE TABLE and
 * INSERT populate `message` only.
 */
struct QueryResult {
    string message;     // status/info text
    vector<string> columnNames; // for SELECT
    vector<vector<std::string>> rows;        // for SELECT
};

/**
 * Executor
 *
 * Takes a parsed Statement (AST) and a Catalog, and runs it:
 *
 *   CREATE_TABLE → registers a new table in the catalog
 *   INSERT       → serializes the row and appends it to the table's heap file
 *   SELECT       → builds an operator tree (SeqScan → Filter → Projection)
 *                   and pulls every resulting row
 */
class Executor {
public:
    explicit Executor(Catalog& catalog) : catalog_(catalog) {}

    QueryResult execute(const Statement& stmt);

private:
    QueryResult executeCreate(const Statement& stmt);
    QueryResult executeInsert(const Statement& stmt);
    QueryResult executeSelect(const Statement& stmt);

    Catalog& catalog_;
};