#include "Parser.h"

using namespace std;

// ── Helpers ───────────────────────────────────────────────────────────────────

const Token& Parser::expect(TokenType type, const string& msg) 
{
    if (peek().type != type) 
    {
        throw runtime_error("Parser error — expected " + msg + ", got '" + peek().value + "'");
    }
    return advance();
}

bool Parser::match(TokenType type) {
    if (peek().type == type) 
    { 
        advance(); return true; 
    }
    return false;
}

// ── Top-level parse ───────────────────────────────────────────────────────────

Statement Parser::parse() 
{
    if (peek().type == TokenType::CREATE) return parseCreate();
    if (peek().type == TokenType::INSERT) return parseInsert();
    if (peek().type == TokenType::SELECT) return parseSelect();

    throw std::runtime_error("Parser error — expected CREATE, INSERT, or SELECT, got '" + peek().value + "'");
}

// ── CREATE TABLE ──────────────────────────────────────────────────────────────
// CREATE TABLE ident '(' colDef (',' colDef)* ')'

Statement Parser::parseCreate() {
    Statement stmt;
    stmt.type = StmtType::CREATE_TABLE;

    expect(TokenType::CREATE, "CREATE");
    expect(TokenType::TABLE,  "TABLE");

    stmt.createTable.tableName = expect(TokenType::IDENTIFIER, "table name").value;

    expect(TokenType::LPAREN, "(");

    // Parse column definitions
    stmt.createTable.columns.push_back(parseColumnDef());
    while (match(TokenType::COMMA)) 
    {
        stmt.createTable.columns.push_back(parseColumnDef());
    }

    expect(TokenType::RPAREN, ")");
    match(TokenType::SEMICOLON);  // optional semicolon

    return stmt;
}

ColumnDef Parser::parseColumnDef() {
    ColumnDef col;
    col.name = expect(TokenType::IDENTIFIER, "column name").value;
    col.type = parseDataType();
    return col;
}

DataType Parser::parseDataType() 
{
    if (match(TokenType::INT))  return DataType::INT;
    if (match(TokenType::TEXT)) return DataType::TEXT;
    throw std::runtime_error("Parser error — expected INT or TEXT, got '" + peek().value + "'");
}

// ── INSERT ────────────────────────────────────────────────────────────────────
// INSERT INTO ident VALUES '(' value (',' value)* ')'

Statement Parser::parseInsert() {
    Statement stmt;
    stmt.type = StmtType::INSERT;

    expect(TokenType::INSERT, "INSERT");
    expect(TokenType::INTO,   "INTO");

    stmt.insert.tableName = expect(TokenType::IDENTIFIER, "table name").value;

    expect(TokenType::VALUES, "VALUES");
    expect(TokenType::LPAREN, "(");

    // Parse values — numbers or strings
    auto parseValue = [&]() -> string {
        const Token& t = peek();
        if (t.type == TokenType::NUMBER || t.type == TokenType::STRING) {
            return advance().value;
        }
        throw std::runtime_error("Parser error — expected value, got '" + t.value + "'");
    };

    stmt.insert.values.push_back(parseValue());
    while (match(TokenType::COMMA)) {
        stmt.insert.values.push_back(parseValue());
    }

    expect(TokenType::RPAREN, ")");
    match(TokenType::SEMICOLON);

    return stmt;
}

// ── SELECT ────────────────────────────────────────────────────────────────────
// SELECT ('*' | ident (',' ident)*) FROM ident (WHERE condition)?

Statement Parser::parseSelect() {
    Statement stmt;
    stmt.type = StmtType::SELECT;

    expect(TokenType::SELECT, "SELECT");

    // Column list
    if (match(TokenType::STAR)) {
        stmt.select.columns.push_back("*");
    } else {
        stmt.select.columns.push_back(
            expect(TokenType::IDENTIFIER, "column name").value);
        while (match(TokenType::COMMA)) {
            stmt.select.columns.push_back(
                expect(TokenType::IDENTIFIER, "column name").value);
        }
    }

    expect(TokenType::FROM, "FROM");
    stmt.select.tableName = expect(TokenType::IDENTIFIER, "table name").value;

    // Optional WHERE clause
    if (match(TokenType::WHERE)) {
        stmt.select.where = parseCondition();
        stmt.select.where.hasCondition = true;
    }

    match(TokenType::SEMICOLON);

    return stmt;
}

Condition Parser::parseCondition() {
    Condition cond;
    cond.column = expect(TokenType::IDENTIFIER, "column name").value;
    cond.op     = parseOp();

    const Token& val = peek();
    if (val.type == TokenType::NUMBER || val.type == TokenType::STRING) {
        cond.value = advance().value;
    } else {
        throw std::runtime_error("Parser error — expected value in condition, got '" +
                                 val.value + "'");
    }
    return cond;
}

OpType Parser::parseOp() {
    TokenType t = peek().type;
    advance();
    switch (t) {
        case TokenType::EQ:  return OpType::EQ;
        case TokenType::NEQ: return OpType::NEQ;
        case TokenType::LT:  return OpType::LT;
        case TokenType::GT:  return OpType::GT;
        case TokenType::LTE: return OpType::LTE;
        case TokenType::GTE: return OpType::GTE;
        default:
            throw std::runtime_error("Parser error — expected operator, got '" + tokens[pos-1].value + "'");
    }
}