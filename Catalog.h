#pragma once

#include <string>
#include <unordered_map>
#include <memory>
#include <stdexcept>
#include "AST.h"
#include "HeapFile.h"
#include "bufferPool.h"

using namespace std;

/**
 * Catalog
 *
 * Tracks every table that has been CREATEd: its column schema and the
 * HeapFile that stores its rows. In a real database this would be
 * persisted to disk (a "system catalog" table); here it's kept in
 * memory for simplicity — tables don't survive a restart.
 */
struct TableInfo {
    vector<ColumnDef> schema;
    unique_ptr<HeapFile> heapFile;
};

class Catalog {
public:
    explicit Catalog(BufferPool* pool) : pool_(pool) {}

    /**
     * Register a new table. Throws if the table already exists.
     */
    void createTable(const string& name, const vector<ColumnDef>& schema) {
        if (tables_.count(name)) 
        {
            throw runtime_error("Catalog: table '" + name + "' already exists");
        }
        auto info = make_unique<TableInfo>();
        info->schema   = schema;
        info->heapFile = make_unique<HeapFile>(pool_);
        tables_[name] = move(info);
    }

    /**
     * Look up a table. Throws if it doesn't exist.
     */
    TableInfo& getTable(const string& name) 
    {
        auto it = tables_.find(name);
        if (it == tables_.end()) {
            throw runtime_error("Catalog: table '" + name + "' does not exist");
        }
        return *it->second;
    }

    bool hasTable(const string& name) const 
    {
        return tables_.count(name) > 0;
    }

private:
    BufferPool* pool_;
    unordered_map<string, unique_ptr<TableInfo>> tables_;
};