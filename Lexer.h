#pragma once

#include <string>
#include <vector>

using namespace std;

// ── Token types ───────────────────────────────────────────────────────────────
enum class TokenType {
    // Keywords
    SELECT,
    FROM,
    WHERE,
    INSERT,
    INTO,
    VALUES,
    CREATE,
    TABLE,
    INT,
    TEXT,

    // Literals
    NUMBER, // 42, 100
    STRING, // 'Alice' (stored without quotes)

    // Identifiers
    IDENTIFIER,  // table names, column names

    // Operators
    EQ,          // =
    NEQ,         // !=
    LT,          // <
    GT,          // >
    LTE,         // <=
    GTE,         // >=

    // Punctuation
    COMMA,       // ,
    LPAREN,      // (
    RPAREN,      // )
    STAR,        // *
    SEMICOLON,   // ;

    // Special
    END          // end of input
};

struct Token {
    TokenType type;
    string value;   // raw text of the token

    Token(TokenType t, string v) : type(t), value(move(v)) {}
};

// ── Lexer ─────────────────────────────────────────────────────────────────────

/**
 * Lexer
 *
 * Scans a SQL string character by character and produces a flat list
 * of tokens. Whitespace is ignored. Keywords are case-insensitive.
 *
 * Usage:
 *   Lexer lex("SELECT name FROM users WHERE id = 42");
 *   auto tokens = lex.tokenize();
 */
class Lexer {

private:
    string input;
    size_t pos;

    char peek() const 
    {
        return pos < input.size() ? input[pos] : '\0'; 
    }
    char peek2() const 
    {
        return pos + 1 < input.size() ? input[pos + 1] : '\0'; 
    }
    char advance()         
    {
        return input[pos++]; 
    }
    bool atEnd() const 
    { 
        return pos >= input.size(); 
    }

    void skipWhitespace();

    Token readNumber();
    Token readString();      // handles 'single quoted strings'
    Token readIdentifierOrKeyword();
    Token readOperatorOrPunct();

    // Convert an uppercase keyword string to its TokenType
    // Returns IDENTIFIER if it's not a keyword
    static TokenType keywordType(const string& upper);    
public:
    explicit Lexer(const string& input) : input(input), pos(0) {}

    // Scan the entire input and return all tokens
    vector<Token> tokenize();


};