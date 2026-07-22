#include <iostream>
#include <cassert>
#include <string>
#include <vector>
#include "Lexer.h"
#include "Parser.h"
#include "AST.h"

static void pass(const char* name) {
    std::cout << "  \xE2\x9C\x94  " << name << "\n";
}

// ── Helpers ───────────────────────────────────────────────────────────────────

static std::vector<Token> lex(const std::string& sql) {
    return Lexer(sql).tokenize();
}

static Statement parse(const std::string& sql) {
    return Parser(lex(sql)).parse();
}

// ── Test 1: Lexer ─────────────────────────────────────────────────────────────

void test_lexer() {
    std::cout << "\n[Lexer]\n";

    // Basic keyword recognition
    auto tokens = lex("SELECT * FROM users");
    assert(tokens[0].type == TokenType::SELECT);
    assert(tokens[1].type == TokenType::STAR);
    assert(tokens[2].type == TokenType::FROM);
    assert(tokens[3].type == TokenType::IDENTIFIER);
    assert(tokens[3].value == "users");
    assert(tokens[4].type == TokenType::END);
    pass("SELECT * FROM tokenizes correctly");

    // Numbers
    tokens = lex("42 100 0");
    assert(tokens[0].type == TokenType::NUMBER && tokens[0].value == "42");
    assert(tokens[1].type == TokenType::NUMBER && tokens[1].value == "100");
    pass("numbers tokenize correctly");

    // String literals
    tokens = lex("'Alice' 'hello world'");
    assert(tokens[0].type == TokenType::STRING && tokens[0].value == "Alice");
    assert(tokens[1].type == TokenType::STRING && tokens[1].value == "hello world");
    pass("string literals tokenize correctly (quotes stripped)");

    // Operators
    tokens = lex("= != < > <= >=");
    assert(tokens[0].type == TokenType::EQ);
    assert(tokens[1].type == TokenType::NEQ);
    assert(tokens[2].type == TokenType::LT);
    assert(tokens[3].type == TokenType::GT);
    assert(tokens[4].type == TokenType::LTE);
    assert(tokens[5].type == TokenType::GTE);
    pass("all operators tokenize correctly");

    // Case insensitive keywords
    tokens = lex("select FROM Where INSERT");
    assert(tokens[0].type == TokenType::SELECT);
    assert(tokens[1].type == TokenType::FROM);
    assert(tokens[2].type == TokenType::WHERE);
    assert(tokens[3].type == TokenType::INSERT);
    pass("keywords are case insensitive");

    // Punctuation
    tokens = lex("( ) , ;");
    assert(tokens[0].type == TokenType::LPAREN);
    assert(tokens[1].type == TokenType::RPAREN);
    assert(tokens[2].type == TokenType::COMMA);
    assert(tokens[3].type == TokenType::SEMICOLON);
    pass("punctuation tokenizes correctly");

    // Full statement
    tokens = lex("SELECT name FROM users WHERE id = 42");
    assert(tokens.size() == 9); // 8 tokens + END
    pass("full SELECT statement produces correct token count");
}

// ── Test 2: CREATE TABLE ──────────────────────────────────────────────────────

void test_parse_create() {
    std::cout << "\n[Parser — CREATE TABLE]\n";

    Statement stmt = parse("CREATE TABLE users (id INT, name TEXT)");
    assert(stmt.type == StmtType::CREATE_TABLE);
    assert(stmt.createTable.tableName == "users");
    assert(stmt.createTable.columns.size() == 2);
    assert(stmt.createTable.columns[0].name == "id");
    assert(stmt.createTable.columns[0].type == DataType::INT);
    assert(stmt.createTable.columns[1].name == "name");
    assert(stmt.createTable.columns[1].type == DataType::TEXT);
    pass("CREATE TABLE with two columns parses correctly");

    // Single column
    stmt = parse("CREATE TABLE products (price INT)");
    assert(stmt.createTable.columns.size() == 1);
    assert(stmt.createTable.columns[0].name == "price");
    pass("CREATE TABLE with one column parses correctly");

    // Many columns
    stmt = parse("CREATE TABLE orders (id INT, userId INT, total INT, note TEXT)");
    assert(stmt.createTable.columns.size() == 4);
    pass("CREATE TABLE with four columns parses correctly");

    // With semicolon
    stmt = parse("CREATE TABLE t (x INT);");
    assert(stmt.createTable.tableName == "t");
    pass("CREATE TABLE with trailing semicolon parses correctly");
}

// ── Test 3: INSERT ────────────────────────────────────────────────────────────

void test_parse_insert() {
    std::cout << "\n[Parser — INSERT]\n";

    Statement stmt = parse("INSERT INTO users VALUES (1, 'Alice')");
    assert(stmt.type == StmtType::INSERT);
    assert(stmt.insert.tableName == "users");
    assert(stmt.insert.values.size() == 2);
    assert(stmt.insert.values[0] == "1");
    assert(stmt.insert.values[1] == "Alice");
    pass("INSERT with int and string parses correctly");

    // All numbers
    stmt = parse("INSERT INTO orders VALUES (42, 7, 999)");
    assert(stmt.insert.values.size() == 3);
    assert(stmt.insert.values[0] == "42");
    assert(stmt.insert.values[2] == "999");
    pass("INSERT with three numbers parses correctly");

    // Single value
    stmt = parse("INSERT INTO counts VALUES (1)");
    assert(stmt.insert.values.size() == 1);
    pass("INSERT with single value parses correctly");
}

// ── Test 4: SELECT ────────────────────────────────────────────────────────────

void test_parse_select() {
    std::cout << "\n[Parser — SELECT]\n";

    // SELECT *
    Statement stmt = parse("SELECT * FROM users");
    assert(stmt.type == StmtType::SELECT);
    assert(stmt.select.columns.size() == 1);
    assert(stmt.select.columns[0] == "*");
    assert(stmt.select.tableName == "users");
    assert(stmt.select.where.hasCondition == false);
    pass("SELECT * FROM parses correctly");

    // SELECT single column
    stmt = parse("SELECT name FROM users");
    assert(stmt.select.columns.size() == 1);
    assert(stmt.select.columns[0] == "name");
    pass("SELECT single column parses correctly");

    // SELECT multiple columns
    stmt = parse("SELECT id, name, age FROM users");
    assert(stmt.select.columns.size() == 3);
    assert(stmt.select.columns[0] == "id");
    assert(stmt.select.columns[1] == "name");
    assert(stmt.select.columns[2] == "age");
    pass("SELECT multiple columns parses correctly");

    // SELECT with WHERE =
    stmt = parse("SELECT name FROM users WHERE id = 42");
    assert(stmt.select.where.hasCondition == true);
    assert(stmt.select.where.column == "id");
    assert(stmt.select.where.op == OpType::EQ);
    assert(stmt.select.where.value == "42");
    pass("SELECT with WHERE = parses correctly");

    // SELECT with WHERE string value
    stmt = parse("SELECT id FROM users WHERE name = 'Alice'");
    assert(stmt.select.where.column == "name");
    assert(stmt.select.where.value == "Alice");
    pass("SELECT with WHERE string value parses correctly");

    // SELECT with all operators
    auto checkOp = [](const std::string& sql, OpType expected) {
        Statement s = Parser(Lexer(sql).tokenize()).parse();
        assert(s.select.where.op == expected);
    };
    checkOp("SELECT x FROM t WHERE a != 1",  OpType::NEQ);
    checkOp("SELECT x FROM t WHERE a < 1",   OpType::LT);
    checkOp("SELECT x FROM t WHERE a > 1",   OpType::GT);
    checkOp("SELECT x FROM t WHERE a <= 1",  OpType::LTE);
    checkOp("SELECT x FROM t WHERE a >= 1",  OpType::GTE);
    pass("SELECT with all WHERE operators parses correctly");
}

// ── Test 5: Error handling ────────────────────────────────────────────────────

void test_errors() {
    std::cout << "\n[Parser — error handling]\n";

    auto shouldThrow = [](const std::string& sql) {
        try {
            Parser(Lexer(sql).tokenize()).parse();
            return false;  // should have thrown
        } catch (const std::exception&) {
            return true;
        }
    };

    assert(shouldThrow("BLAH blah blah"));
    pass("unknown statement throws");

    assert(shouldThrow("SELECT FROM users"));
    pass("SELECT missing columns throws");

    assert(shouldThrow("CREATE TABLE (id INT)"));
    pass("CREATE TABLE missing name throws");

    assert(shouldThrow("INSERT INTO VALUES (1)"));
    pass("INSERT missing table name throws");
}

// ── main ──────────────────────────────────────────────────────────────────────

int main() {
    std::cout << "=== Phase 3 Tests ===\n";
    try {
        test_lexer();
        test_parse_create();
        test_parse_insert();
        test_parse_select();
        test_errors();
        std::cout << "\n\xE2\x9C\x85  All Phase 3 tests passed.\n";
    } catch (const std::exception& e) {
        std::cerr << "\n\xE2\x9D\x8C  Exception: " << e.what() << "\n";
        return 1;
    }
    return 0;
}