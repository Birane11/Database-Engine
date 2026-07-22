#include "Executor.h"
#include "SeqScanOperator.h"
#include "FilterOperator.h"
#include "ProjectionOperator.h"
#include "Tuple.h"

QueryResult Executor::execute(const Statement& stmt) {
    switch (stmt.type) {
        case StmtType::CREATE_TABLE: return executeCreate(stmt);
        case StmtType::INSERT:       return executeInsert(stmt);
        case StmtType::SELECT:       return executeSelect(stmt);
    }
    throw std::runtime_error("Executor: unknown statement type");
}

// ── CREATE TABLE ──────────────────────────────────────────────────────────────

QueryResult Executor::executeCreate(const Statement& stmt) {
    const auto& ct = stmt.createTable;
    catalog_.createTable(ct.tableName, ct.columns);

    QueryResult result;
    result.message = "Table '" + ct.tableName + "' created (" +
                      std::to_string(ct.columns.size()) + " columns)";
    return result;
}

// ── INSERT ────────────────────────────────────────────────────────────────────

QueryResult Executor::executeInsert(const Statement& stmt) {
    const auto& ins = stmt.insert;
    TableInfo& table = catalog_.getTable(ins.tableName);

    if (ins.values.size() != table.schema.size()) {
        throw std::runtime_error("Executor: INSERT has " +
            std::to_string(ins.values.size()) + " values but table '" +
            ins.tableName + "' has " + std::to_string(table.schema.size()) + " columns");
    }

    auto bytes = Tuple::serialize(ins.values, table.schema);
    RID rid = table.heapFile->insertTuple(bytes);

    QueryResult result;
    result.message = "Inserted 1 row into '" + ins.tableName + "' (page " +
                      std::to_string(rid.pageId) + ", slot " +
                      std::to_string(rid.slotId) + ")";
    return result;
}

// ── SELECT ────────────────────────────────────────────────────────────────────

QueryResult Executor::executeSelect(const Statement& stmt) {
    const auto& sel = stmt.select;
    TableInfo& table = catalog_.getTable(sel.tableName);

    // Build the operator tree: SeqScan → [Filter] → Projection
    std::unique_ptr<Operator> plan =
        std::make_unique<SeqScanOperator>(table.heapFile.get(), table.schema);

    if (sel.where.hasCondition) {
        plan = std::make_unique<FilterOperator>(std::move(plan), sel.where, table.schema);
    }

    plan = std::make_unique<ProjectionOperator>(std::move(plan), sel.columns, table.schema);

    // Execute
    QueryResult result;

    // Resolve output column names (handles SELECT *)
    if (sel.columns.size() == 1 && sel.columns[0] == "*") {
        for (const auto& col : table.schema) result.columnNames.push_back(col.name);
    } else {
        result.columnNames = sel.columns;
    }

    plan->init();
    std::vector<std::string> row;
    while (plan->next(row)) {
        result.rows.push_back(row);
    }
    plan->close();

    result.message = std::to_string(result.rows.size()) + " row(s) returned";
    return result;
}