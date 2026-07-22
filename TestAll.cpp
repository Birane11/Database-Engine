#include <iostream>
#include <cassert>
#include <vector>
#include <string>
#include <algorithm>
#include <filesystem>
#include "page.h"
#include "diskManager.h"
#include "bufferPool.h"
#include "btreePage.h"
#include "btree.h"
#include "AST.h"
#include "Lexer.h"
#include "Parser.h"
#include "Tuple.h"
#include "HeapPage.h"
#include "HeapFile.h"
#include "Catalog.h"
#include "Executor.h"
#include "WAL.h"
#include "Recovery.h"

namespace fs = std::filesystem;

static int passed = 0;
static int failed = 0;

static void pass(const char* name) {
    std::cout << "  \xE2\x9C\x94  " << name << "\n";
    passed++;
}

static void fail(const char* name) {
    std::cerr << "  \xE2\x9D\x8C  FAILED: " << name << "\n";
    failed++;
}

#define CHECK(expr, name) do { if (expr) pass(name); else fail(name); } while(0)

static Statement parseSQL(const std::string& sql) {
    return Parser(Lexer(sql).tokenize()).parse();
}

static QueryResult run(Executor& exec, const std::string& sql) {
    return exec.execute(parseSQL(sql));
}

// ─────────────────────────────────────────────────────────────────────────────
// Phase 1: Storage engine
// ─────────────────────────────────────────────────────────────────────────────

void test_phase1() {
    std::cout << "\n[Phase 1 — Storage Engine]\n";
    const std::string path = "./integration_p1.dbf";
    if (fs::exists(path)) fs::remove(path);

    {
        diskManager dm(path);
        BufferPool  bp(8, &dm);

        // New pages
        page_id_t id0, id1;
        Page* p0 = bp.newPage(&id0);
        Page* p1 = bp.newPage(&id1);
        CHECK(p0 && p1, "allocate two pages");
        CHECK(id0 == 0 && id1 == 1, "page ids are sequential");

        // Write and read back
        std::strcpy(p0->data(), "storage engine works");
        bp.unpinPage(id0, true);
        bp.unpinPage(id1, false);

        // Evict and reload
        for (int i = 2; i < 10; ++i) {
            page_id_t tmp;
            Page* p = bp.newPage(&tmp);
            if (p) bp.unpinPage(tmp, false);
        }

        Page* reloaded = bp.findPage(id0);
        CHECK(reloaded != nullptr, "evicted page reloads from disk");
        CHECK(std::string(reloaded->data()) == "storage engine works", "data survives eviction");
        bp.unpinPage(id0, false);
        bp.flushAll();
    }

    fs::remove(path);
}

// ─────────────────────────────────────────────────────────────────────────────
// Phase 2: B+ Tree
// ─────────────────────────────────────────────────────────────────────────────

void test_phase2() {
    std::cout << "\n[Phase 2 — B+ Tree]\n";
    const std::string path = "./integration_p2.dbf";
    if (fs::exists(path)) fs::remove(path);

    {
        diskManager dm(path);
        BufferPool  bp(64, &dm);
        BTree       tree(&bp);

        // Insert 500 keys in random order
        std::vector<int> keys;
        for (int i = 1; i <= 500; ++i) keys.push_back(i);
        for (int i = 499; i > 0; --i) {
            int j = (i * 37 + 13) % (i + 1);
            std::swap(keys[i], keys[j]);
        }
        for (int k : keys) tree.insert(k, k * 10);

        CHECK(tree.search(1)   == 10,  "search smallest key");
        CHECK(tree.search(250) == 2500,"search middle key");
        CHECK(tree.search(500) == 5000,"search largest key");
        CHECK(tree.search(999) == -1,  "search missing key returns -1");

        std::vector<val_t> results;
        tree.rangeScan(10, 20, results);
        CHECK(results.size() == 11, "range scan [10,20] returns 11 keys");

        results.clear();
        tree.rangeScan(1, 500, results);
        CHECK(results.size() == 500, "full range scan returns all 500 keys");

        bp.flushAll();
    }

    fs::remove(path);
}

// ─────────────────────────────────────────────────────────────────────────────
// Phase 3: Lexer + Parser
// ─────────────────────────────────────────────────────────────────────────────

void test_phase3() {
    std::cout << "\n[Phase 3 — SQL Lexer + Parser]\n";

    // CREATE TABLE
    Statement s = parseSQL("CREATE TABLE employees (id INT, name TEXT, salary INT)");
    CHECK(s.type == StmtType::CREATE_TABLE, "CREATE TABLE parses correctly");
    CHECK(s.createTable.tableName == "employees", "table name parsed");
    CHECK(s.createTable.columns.size() == 3, "3 columns parsed");

    // INSERT
    s = parseSQL("INSERT INTO employees VALUES (1, 'Alice', 90000)");
    CHECK(s.type == StmtType::INSERT, "INSERT parses correctly");
    CHECK(s.insert.values[1] == "Alice", "string value parsed");

    // SELECT with WHERE
    s = parseSQL("SELECT name, salary FROM employees WHERE salary >= 80000");
    CHECK(s.type == StmtType::SELECT, "SELECT parses correctly");
    CHECK(s.select.columns.size() == 2, "2 columns in SELECT");
    CHECK(s.select.where.hasCondition, "WHERE clause parsed");
    CHECK(s.select.where.op == OpType::GTE, "GTE operator parsed");

    // Case insensitive
    s = parseSQL("select * from employees");
    CHECK(s.type == StmtType::SELECT, "lowercase SQL parses correctly");
    CHECK(s.select.columns[0] == "*", "SELECT * parsed");

    // Error handling
    bool threw = false;
    try { parseSQL("DROP TABLE employees"); } catch (...) { threw = true; }
    CHECK(threw, "unsupported statement throws");
}

// ─────────────────────────────────────────────────────────────────────────────
// Phase 4: Tuple + HeapFile
// ─────────────────────────────────────────────────────────────────────────────

void test_phase4() {
    std::cout << "\n[Phase 4 — Heap File + Tuple]\n";
    const std::string path = "./integration_p4.dbf";
    if (fs::exists(path)) fs::remove(path);

    std::vector<ColumnDef> schema = {
        {"id",   DataType::INT},
        {"name", DataType::TEXT},
        {"age",  DataType::INT}
    };

    {
        diskManager dm(path);
        BufferPool  bp(16, &dm);
        HeapFile    hf(&bp);

        // Insert 200 rows to force multiple pages
        for (int i = 0; i < 200; ++i) {
            auto bytes = Tuple::serialize(
                {std::to_string(i), "user_" + std::to_string(i), std::to_string(20 + i % 50)},
                schema
            );
            hf.insertTuple(bytes);
        }

        CHECK(hf.numPages() > 1, "200 rows span multiple heap pages");

        // Scan all
        int count = 0;
        hf.scanAll([&](const RID&, const std::vector<char>& data) {
            auto vals = Tuple::deserialize(data.data(), data.size(), schema);
            count++;
            (void)vals;
        });
        CHECK(count == 200, "scanAll visits all 200 rows");

        // Delete and verify scan skips tombstones
        RID first = {0, 0};
        hf.deleteTuple(first);
        count = 0;
        hf.scanAll([&](const RID&, const std::vector<char>&) { count++; });
        CHECK(count == 199, "scanAll skips deleted row");

        bp.flushAll();
    }

    fs::remove(path);
}

// ─────────────────────────────────────────────────────────────────────────────
// Phase 5: Query Executor
// ─────────────────────────────────────────────────────────────────────────────

void test_phase5() {
    std::cout << "\n[Phase 5 — Query Executor]\n";
    const std::string path = "./integration_p5.dbf";
    if (fs::exists(path)) fs::remove(path);

    {
        diskManager dm(path);
        BufferPool  bp(32, &dm);
        Catalog     cat(&bp);
        Executor    exec(cat);

        run(exec, "CREATE TABLE products (id INT, name TEXT, price INT)");

        run(exec, "INSERT INTO products VALUES (1, 'Apple', 3)");
        run(exec, "INSERT INTO products VALUES (2, 'Banana', 1)");
        run(exec, "INSERT INTO products VALUES (3, 'Cherry', 5)");
        run(exec, "INSERT INTO products VALUES (4, 'Date', 8)");
        run(exec, "INSERT INTO products VALUES (5, 'Elderberry', 12)");

        // SELECT *
        auto r = run(exec, "SELECT * FROM products");
        CHECK(r.rows.size() == 5, "SELECT * returns all 5 rows");
        CHECK(r.columnNames[0] == "id", "column names correct");

        // SELECT specific columns
        r = run(exec, "SELECT name FROM products");
        CHECK(r.rows.size() == 5, "SELECT name returns 5 rows");
        CHECK(r.rows[0].size() == 1, "only 1 column in result");

        // WHERE =
        r = run(exec, "SELECT name FROM products WHERE id = 3");
        CHECK(r.rows.size() == 1 && r.rows[0][0] == "Cherry", "WHERE = filters correctly");

        // WHERE >
        r = run(exec, "SELECT id FROM products WHERE price > 5");
        CHECK(r.rows.size() == 2, "WHERE > returns 2 rows");

        // WHERE TEXT
        r = run(exec, "SELECT price FROM products WHERE name = 'Banana'");
        CHECK(r.rows.size() == 1 && r.rows[0][0] == "1", "WHERE on TEXT column works");

        // No matches
        r = run(exec, "SELECT * FROM products WHERE price = 999");
        CHECK(r.rows.empty(), "WHERE with no matches returns empty result");

        // Multiple tables
        run(exec, "CREATE TABLE orders (order_id INT, product_id INT)");
        run(exec, "INSERT INTO orders VALUES (1, 2)");
        run(exec, "INSERT INTO orders VALUES (2, 5)");
        r = run(exec, "SELECT * FROM orders");
        CHECK(r.rows.size() == 2, "second table works independently");

        bp.flushAll();
    }

    fs::remove(path);
}

// ─────────────────────────────────────────────────────────────────────────────
// Phase 7: WAL + Recovery
// ─────────────────────────────────────────────────────────────────────────────

void test_phase7() {
    std::cout << "\n[Phase 7 — WAL + Crash Recovery]\n";
    const std::string db_path  = "./integration_p7.dbf";
    const std::string log_path = "./integration_p7.log";
    if (fs::exists(db_path))  fs::remove(db_path);
    if (fs::exists(log_path)) fs::remove(log_path);

    // Write 3 transactions: 1 commits, 1 doesn't, 1 commits
    char p0[PAGE_SIZE] = {}; std::strcpy(p0, "transaction 1 — committed");
    char p1[PAGE_SIZE] = {}; std::strcpy(p1, "transaction 2 — NOT committed");
    char p2[PAGE_SIZE] = {}; std::strcpy(p2, "transaction 3 — committed");

    {
        WAL wal(log_path);
        wal.logBegin(); wal.logWrite(0, p0); wal.logCommit();
        wal.logBegin(); wal.logWrite(1, p1); // crash — no commit
        wal.logBegin(); wal.logWrite(2, p2); wal.logCommit();
    }

    int restored = Recovery::recover(log_path, db_path);
    CHECK(restored == 2, "2 committed pages recovered");

    {
        diskManager dm(db_path);
        char buf[PAGE_SIZE] = {};

        dm.readPage(0, buf);
        CHECK(std::string(buf) == "transaction 1 — committed", "page 0 correct after recovery");

        dm.readPage(2, buf);
        CHECK(std::string(buf) == "transaction 3 — committed", "page 2 correct after recovery");
    }

    CHECK(restored == 2, "uncommitted transaction 2 not replayed");

    // WAL LSN sequencing
    {
        WAL wal(log_path);
        lsn_t l1 = wal.logBegin();
        lsn_t l2 = wal.logWrite(0, p0);
        lsn_t l3 = wal.logCommit();
        CHECK(l1 < l2 && l2 < l3, "LSNs are strictly increasing");
    }

    fs::remove(db_path);
    fs::remove(log_path);
}

// ─────────────────────────────────────────────────────────────────────────────
// Full end-to-end: SQL → parse → execute → heap → scan → recover
// ─────────────────────────────────────────────────────────────────────────────

void test_end_to_end() {
    std::cout << "\n[End-to-End Integration]\n";
    const std::string path = "./integration_e2e.dbf";
    if (fs::exists(path)) fs::remove(path);

    {
        diskManager dm(path);
        BufferPool  bp(64, &dm);
        Catalog     cat(&bp);
        Executor    exec(cat);

        // Build a realistic schema
        run(exec, "CREATE TABLE employees (id INT, name TEXT, dept TEXT, salary INT)");

        // Insert 100 employees across 3 departments
        const char* depts[] = {"Engineering", "Sales", "HR"};
        for (int i = 1; i <= 100; ++i) {
            std::string sql = "INSERT INTO employees VALUES (" +
                std::to_string(i) + ", 'Employee" + std::to_string(i) +
                "', '" + depts[i % 3] + "', " +
                std::to_string(40000 + (i % 10) * 5000) + ")";
            run(exec, sql);
        }

        auto r = run(exec, "SELECT * FROM employees");
        CHECK(r.rows.size() == 100, "all 100 employees inserted and retrieved");

        r = run(exec, "SELECT id FROM employees WHERE salary = 85000");
        CHECK(!r.rows.empty(), "salary filter finds results");

        // All found rows should have salary 90000
        r = run(exec, "SELECT salary FROM employees WHERE salary >= 85000");
        bool all_high = true;
        for (auto& row : r.rows) if (std::stoi(row[0]) < 85000) all_high = false;
        CHECK(all_high, "WHERE >= filters out low salaries correctly");

        // Column projection
        r = run(exec, "SELECT name, salary FROM employees WHERE id = 50");
        CHECK(r.rows.size() == 1, "lookup by id=50 finds one row");
        CHECK(r.rows[0].size() == 2, "projection returns only 2 columns");
        CHECK(r.rows[0][0] == "Employee50", "name column correct");

        bp.flushAll();
    }

    fs::remove(path);
}

// ─────────────────────────────────────────────────────────────────────────────
// main
// ─────────────────────────────────────────────────────────────────────────────

int main() {
    std::cout << "=== Full Integration Test Suite ===\n";

    try {
        test_phase1();
        test_phase2();
        test_phase3();
        test_phase4();
        test_phase5();
        test_phase7();
        test_end_to_end();
    } catch (const std::exception& e) {
        std::cerr << "\n\xE2\x9D\x8C  Unexpected exception: " << e.what() << "\n";
        failed++;
    }

    std::cout << "\n══════════════════════════════════\n";
    std::cout << "  Passed: " << passed << "\n";
    std::cout << "  Failed: " << failed << "\n";
    std::cout << "══════════════════════════════════\n";

    if (failed == 0)
        std::cout << "\n\xE2\x9C\x85  All integration tests passed.\n";
    else
        std::cout << "\n\xE2\x9D\x8C  " << failed << " test(s) failed.\n";

    return failed == 0 ? 0 : 1;
}