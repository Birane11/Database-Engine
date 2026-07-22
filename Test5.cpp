#include <iostream>
#include <cassert>
#include <vector>
#include <string>
#include <algorithm>
#include <filesystem>
#include "page.h"
#include "diskManager.h"
#include "bufferPool.h"
#include "AST.h"
#include "Lexer.h"
#include "Parser.h"
#include "Catalog.h"
#include "Executor.h"

namespace fs = std::filesystem;

static void pass(const char* name) {
    std::cout << "  \xE2\x9C\x94  " << name << "\n";
}

static Statement parseSQL(const std::string& sql) {
    return Parser(Lexer(sql).tokenize()).parse();
}

// ── Test 1: CREATE TABLE ──────────────────────────────────────────────────────

void test_create_table() {
    std::cout << "\n[CREATE TABLE]\n";

    const std::string path = "./exec_create.dbf";
    if (fs::exists(path)) fs::remove(path);

    {
        diskManager dm(path);
        BufferPool  bp(16, &dm);
        Catalog     cat(&bp);
        Executor    exec(cat);

        QueryResult r = exec.execute(parseSQL("CREATE TABLE users (id INT, name TEXT, age INT)"));
        assert(r.message.find("created") != std::string::npos);
        assert(cat.hasTable("users"));
        pass("CREATE TABLE registers table in catalog");

        // Creating it again should throw
        bool threw = false;
        try {
            exec.execute(parseSQL("CREATE TABLE users (id INT)"));
        } catch (const std::exception&) {
            threw = true;
        }
        assert(threw);
        pass("duplicate CREATE TABLE throws");

        bp.flushAll();
    }
    fs::remove(path);
}

// ── Test 2: INSERT + SELECT * ─────────────────────────────────────────────────

void test_insert_select_star() {
    std::cout << "\n[INSERT + SELECT *]\n";

    const std::string path = "./exec_insert.dbf";
    if (fs::exists(path)) fs::remove(path);

    {
        diskManager dm(path);
        BufferPool  bp(16, &dm);
        Catalog     cat(&bp);
        Executor    exec(cat);

        exec.execute(parseSQL("CREATE TABLE users (id INT, name TEXT, age INT)"));

        exec.execute(parseSQL("INSERT INTO users VALUES (1, 'Alice', 30)"));
        exec.execute(parseSQL("INSERT INTO users VALUES (2, 'Bob', 25)"));
        exec.execute(parseSQL("INSERT INTO users VALUES (3, 'Carol', 35)"));
        pass("3 INSERTs succeed");

        QueryResult r = exec.execute(parseSQL("SELECT * FROM users"));
        assert(r.columnNames.size() == 3);
        assert(r.columnNames[0] == "id");
        assert(r.columnNames[1] == "name");
        assert(r.columnNames[2] == "age");
        assert(r.rows.size() == 3);
        pass("SELECT * returns all rows with correct column names");

        // Verify row contents
        assert(r.rows[0][0] == "1" && r.rows[0][1] == "Alice" && r.rows[0][2] == "30");
        assert(r.rows[1][0] == "2" && r.rows[1][1] == "Bob"   && r.rows[1][2] == "25");
        assert(r.rows[2][0] == "3" && r.rows[2][1] == "Carol" && r.rows[2][2] == "35");
        pass("row values match what was inserted, in insertion order");

        // Insert into nonexistent table throws
        bool threw = false;
        try {
            exec.execute(parseSQL("INSERT INTO ghosts VALUES (1, 'x', 2)"));
        } catch (const std::exception&) {
            threw = true;
        }
        assert(threw);
        pass("INSERT into nonexistent table throws");

        bp.flushAll();
    }
    fs::remove(path);
}

// ── Test 3: SELECT with column list ──────────────────────────────────────────

void test_select_columns() {
    std::cout << "\n[SELECT column list]\n";

    const std::string path = "./exec_cols.dbf";
    if (fs::exists(path)) fs::remove(path);

    {
        diskManager dm(path);
        BufferPool  bp(16, &dm);
        Catalog     cat(&bp);
        Executor    exec(cat);

        exec.execute(parseSQL("CREATE TABLE users (id INT, name TEXT, age INT)"));
        exec.execute(parseSQL("INSERT INTO users VALUES (1, 'Alice', 30)"));
        exec.execute(parseSQL("INSERT INTO users VALUES (2, 'Bob', 25)"));

        // Single column
        QueryResult r = exec.execute(parseSQL("SELECT name FROM users"));
        assert(r.columnNames.size() == 1 && r.columnNames[0] == "name");
        assert(r.rows.size() == 2);
        assert(r.rows[0][0] == "Alice");
        assert(r.rows[1][0] == "Bob");
        pass("SELECT single column returns only that column");

        // Reordered / subset columns
        r = exec.execute(parseSQL("SELECT age, id FROM users"));
        assert(r.columnNames[0] == "age" && r.columnNames[1] == "id");
        assert(r.rows[0][0] == "30" && r.rows[0][1] == "1"); // Alice: age=30, id=1
        pass("SELECT reordered columns returns correct order");

        // Unknown column throws
        bool threw = false;
        try {
            exec.execute(parseSQL("SELECT nope FROM users"));
        } catch (const std::exception&) {
            threw = true;
        }
        assert(threw);
        pass("SELECT unknown column throws");

        bp.flushAll();
    }
    fs::remove(path);
}

// ── Test 4: WHERE filtering ────────────────────────────────────────────────────

void test_where_filter() {
    std::cout << "\n[WHERE filtering]\n";

    const std::string path = "./exec_where.dbf";
    if (fs::exists(path)) fs::remove(path);

    {
        diskManager dm(path);
        BufferPool  bp(16, &dm);
        Catalog     cat(&bp);
        Executor    exec(cat);

        exec.execute(parseSQL("CREATE TABLE users (id INT, name TEXT, age INT)"));
        exec.execute(parseSQL("INSERT INTO users VALUES (1, 'Alice', 30)"));
        exec.execute(parseSQL("INSERT INTO users VALUES (2, 'Bob', 25)"));
        exec.execute(parseSQL("INSERT INTO users VALUES (3, 'Carol', 35)"));
        exec.execute(parseSQL("INSERT INTO users VALUES (4, 'Dave', 25)"));

        // Equality on INT
        QueryResult r = exec.execute(parseSQL("SELECT name FROM users WHERE age = 25"));
        assert(r.rows.size() == 2);
        assert(r.rows[0][0] == "Bob");
        assert(r.rows[1][0] == "Dave");
        pass("WHERE = on INT column filters correctly");

        // Greater than
        r = exec.execute(parseSQL("SELECT name FROM users WHERE age > 25"));
        assert(r.rows.size() == 2);
        assert(r.rows[0][0] == "Alice");
        assert(r.rows[1][0] == "Carol");
        pass("WHERE > on INT column filters correctly");

        // Less than or equal
        r = exec.execute(parseSQL("SELECT id FROM users WHERE age <= 25"));
        assert(r.rows.size() == 2);
        pass("WHERE <= on INT column filters correctly");

        // Not equal
        r = exec.execute(parseSQL("SELECT name FROM users WHERE age != 25"));
        assert(r.rows.size() == 2);
        pass("WHERE != on INT column filters correctly");

        // Equality on TEXT
        r = exec.execute(parseSQL("SELECT id FROM users WHERE name = 'Carol'"));
        assert(r.rows.size() == 1);
        assert(r.rows[0][0] == "3");
        pass("WHERE = on TEXT column filters correctly");

        // No matches
        r = exec.execute(parseSQL("SELECT id FROM users WHERE age = 999"));
        assert(r.rows.empty());
        pass("WHERE with no matches returns empty result");

        // Numeric comparison correctness (9 < 10, not lexicographic)
        exec.execute(parseSQL("INSERT INTO users VALUES (5, 'Eve', 9)"));
        exec.execute(parseSQL("INSERT INTO users VALUES (6, 'Frank', 10)"));
        r = exec.execute(parseSQL("SELECT name FROM users WHERE age < 10"));
        // Should include Eve (9), Bob(25)? no -- 25 not < 10. Only Eve.
        bool foundEve = false;
        for (auto& row : r.rows) if (row[0] == "Eve") foundEve = true;
        assert(foundEve);
        for (auto& row : r.rows) assert(row[0] != "Frank"); // 10 is not < 10
        pass("numeric comparison is correct (not lexicographic)");

        bp.flushAll();
    }
    fs::remove(path);
}

// ── Test 5: End-to-end with many rows ────────────────────────────────────────

void test_end_to_end() {
    std::cout << "\n[End-to-end]\n";

    const std::string path = "./exec_e2e.dbf";
    if (fs::exists(path)) fs::remove(path);

    {
        diskManager dm(path);
        BufferPool  bp(32, &dm);
        Catalog     cat(&bp);
        Executor    exec(cat);

        exec.execute(parseSQL("CREATE TABLE nums (id INT, label TEXT)"));

        const int N = 200;
        for (int i = 0; i < N; ++i) {
            std::string sql = "INSERT INTO nums VALUES (" + std::to_string(i) +
                              ", 'item" + std::to_string(i) + "')";
            exec.execute(parseSQL(sql));
        }
        pass("200 INSERTs across multiple heap pages succeed");

        QueryResult r = exec.execute(parseSQL("SELECT * FROM nums"));
        assert(r.rows.size() == 200);
        pass("SELECT * returns all 200 rows");

        r = exec.execute(parseSQL("SELECT label FROM nums WHERE id = 150"));
        assert(r.rows.size() == 1);
        assert(r.rows[0][0] == "item150");
        pass("SELECT with WHERE finds correct row among 200");

        r = exec.execute(parseSQL("SELECT id FROM nums WHERE id >= 195"));
        assert(r.rows.size() == 5); // 195,196,197,198,199
        pass("range-style WHERE returns correct count");

        bp.flushAll();
    }
    fs::remove(path);
}

// ── main ──────────────────────────────────────────────────────────────────────

int main() {
    std::cout << "=== Phase 5 Tests ===\n";
    try {
        test_create_table();
        test_insert_select_star();
        test_select_columns();
        test_where_filter();
        test_end_to_end();
        std::cout << "\n\xE2\x9C\x85  All Phase 5 tests passed.\n";
    } catch (const std::exception& e) {
        std::cerr << "\n\xE2\x9D\x8C  Exception: " << e.what() << "\n";
        return 1;
    }
    return 0;
}