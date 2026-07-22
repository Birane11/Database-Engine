#pragma once

#include <string>
#include <vector>
#include <memory>

using namespace std;

// ── Column definition (used in CREATE TABLE) ────
enum class DataType {
    INT,
    TEXT
};

struct ColumnDef {
    string name;
    DataType type;
};

// ── Expression (used in WHERE clause) ───
// We support simple comparisons: col OP value
// e.g. id = 42, age > 25, name = 'Alice'
enum class OpType {
    EQ,   // =
    NEQ,  // !=
    LT,   // <
    GT,   // >
    LTE,  // <=
    GTE   // >=
};

struct Condition {
    string column;   // left side  — always a column name
    OpType op;       // operator
    string value;    // right side — always a literal (number or string)
    bool hasCondition = false;
};

// ── Statement types ───

struct CreateTableStmt {
    string tableName;
    vector<ColumnDef> columns;
};

struct InsertStmt {
    string tableName;
    vector<string> values;   // raw string values in order
};

struct SelectStmt {
    vector<string> columns;   // ["*"] for SELECT *
    string tableName;
    Condition where;     // where.hasCondition = false if no WHERE
};

// ── Top-level statement variant ───
// Using a tagged union so the executor can switch on type
enum class StmtType {
    CREATE_TABLE,
    INSERT,
    SELECT
};

struct Statement {
    StmtType type;

    // Only one of these is populated depending on type
    CreateTableStmt createTable;
    InsertStmt insert;
    SelectStmt select;
};