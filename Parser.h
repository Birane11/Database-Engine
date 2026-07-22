#pragma once

#include "Lexer.h"
#include "AST.h"
#include <vector>
#include <stdexcept>

using namespace std;
/**
 * Parser
 *
 * Consumes a token list produced by the Lexer and builds a Statement AST.
 * Uses recursive descent — one method per grammar rule.
 *
 * Supported grammar:
 *
 *   statement     → createStmt | insertStmt | selectStmt
 *
 *   createStmt    → CREATE TABLE ident '(' colDefList ')'
 *   colDefList    → colDef (',' colDef)*
 *   colDef        → ident dataType
 *   dataType      → INT | TEXT
 *
 *   insertStmt    → INSERT INTO ident VALUES '(' valueList ')'
 *   valueList     → value (',' value)*
 *   value         → NUMBER | STRING
 *
 *   selectStmt    → SELECT colList FROM ident (WHERE condition)?
 *   colList       → '*' | ident (',' ident)*
 *   condition     → ident op value
 *   op            → '=' | '!=' | '<' | '>' | '<=' | '>='
 *
 * Usage:
 *   Lexer lex("SELECT name FROM users WHERE id = 42");
 *   Parser parser(lex.tokenize());
 *   Statement stmt = parser.parse();
 */
class Parser {
public:
    explicit Parser(vector<Token> tokens)
        : tokens(move(tokens)), pos(0) {}

    Statement parse();

private:
    vector<Token> tokens;
    size_t pos;

    // ── Token navigation ─────────────────────────────────────────────────────
    const Token& peek() const 
    { 
        return tokens[pos]; 
    }
    const Token& advance()       
    { 
        return tokens[pos++]; 
    }
    bool atEnd() const 
    { 
        return tokens[pos].type == TokenType::END; 
    }

    // Consume the next token if it matches expected type, else throw
    const Token& expect(TokenType type, const std::string& msg);

    // Return true and advance if next token matches type
    bool match(TokenType type);

    // ── Grammar rules ────────────────────────────────────────────────────────
    Statement parseCreate();
    Statement parseInsert();
    Statement parseSelect();

    ColumnDef parseColumnDef();
    Condition parseCondition();
    OpType    parseOp();
    DataType  parseDataType();
};