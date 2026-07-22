#include "Lexer.h"
#include <cctype>
#include <stdexcept>
#include <algorithm>

using namespace std;

// ── Keyword table ───────
TokenType Lexer::keywordType(const string& upper) {
    if (upper == "SELECT")  return TokenType::SELECT;
    if (upper == "FROM")    return TokenType::FROM;
    if (upper == "WHERE")   return TokenType::WHERE;
    if (upper == "INSERT")  return TokenType::INSERT;
    if (upper == "INTO")    return TokenType::INTO;
    if (upper == "VALUES")  return TokenType::VALUES;
    if (upper == "CREATE")  return TokenType::CREATE;
    if (upper == "TABLE")   return TokenType::TABLE;
    if (upper == "INT")     return TokenType::INT;
    if (upper == "TEXT")    return TokenType::TEXT;
    return TokenType::IDENTIFIER;
}

// ── Main tokenize loop ──────
vector<Token> Lexer::tokenize() {
    vector<Token> tokens;

    while (!atEnd()) {
        skipWhitespace();
        if (atEnd()) break;

        char c = peek();

        if (isdigit(c)) {
            tokens.push_back(readNumber());
        } else if (c == '\'') {
            tokens.push_back(readString());
        } else if (isalpha(c) || c == '_') {
            tokens.push_back(readIdentifierOrKeyword());
        } else {
            tokens.push_back(readOperatorOrPunct());
        }
    }

    tokens.emplace_back(TokenType::END, "");
    return tokens;
}

// ── Helpers ───────────────────────────────────────────────────────────────────

void Lexer::skipWhitespace() {
    while (!atEnd() && isspace(peek())) advance();
}

Token Lexer::readNumber() {
    string num;
    while (!atEnd() && isdigit(peek())) {
        num += advance();
    }
    return { TokenType::NUMBER, num };
}

Token Lexer::readString() {
    advance();  // consume opening '
    std::string str;
    while (!atEnd() && peek() != '\'') {
        str += advance();
    }
    if (atEnd()) throw runtime_error("Lexer: unterminated string literal");
    advance();  // consume closing '
    return { TokenType::STRING, str };
}

Token Lexer::readIdentifierOrKeyword() {
    std::string word;
    while (!atEnd() && (isalnum(peek()) || peek() == '_')) {
        word += advance();
    }

    // Convert to uppercase for keyword matching (case-insensitive keywords)
    string upper = word;
    transform(upper.begin(), upper.end(), upper.begin(), ::toupper);

    TokenType type = keywordType(upper);
    // For keywords store the uppercase form; for identifiers keep original
    return { type, type == TokenType::IDENTIFIER ? word : upper };
}

Token Lexer::readOperatorOrPunct() {
    char c = advance();
    switch (c) {
        case ',':  return { TokenType::COMMA,     "," };
        case '(':  return { TokenType::LPAREN,    "(" };
        case ')':  return { TokenType::RPAREN,    ")" };
        case '*':  return { TokenType::STAR,      "*" };
        case ';':  return { TokenType::SEMICOLON, ";" };
        case '=':  return { TokenType::EQ,        "=" };
        case '<':
            if (peek() == '=') { advance(); return { TokenType::LTE, "<=" }; }
            return { TokenType::LT, "<" };
        case '>':
            if (peek() == '=') { advance(); return { TokenType::GTE, ">=" }; }
            return { TokenType::GT, ">" };
        case '!':
            if (peek() == '=') { advance(); return { TokenType::NEQ, "!=" }; }
            throw runtime_error(std::string("Lexer: unexpected character '") + c + "'");
        default:
            throw runtime_error(std::string("Lexer: unexpected character '") + c + "'");
    }
}