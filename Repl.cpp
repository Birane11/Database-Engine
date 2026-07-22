#include <iostream>
#include <sstream>
#include <string>
#include <vector>
#include <iomanip>
#include "Lexer.h"
#include "Parser.h"
#include "Catalog.h"
#include "Executor.h"
#include "diskManager.h"
#include "bufferPool.h"

// ── Pretty-print a QueryResult as a table ─────────────────────────────────────

static void printTable(const QueryResult& result) 
{
    if (result.columnNames.empty()) 
    {
        cout << result.message << "\n";
        return;
    }

    // Compute column widths (min width = header length)
    vector<size_t> widths;
    for (const auto& name : result.columnNames) widths.push_back(name.size());
    for (const auto& row : result.rows) 
    {
        for (size_t i = 0; i < row.size(); ++i) 
        {
            widths[i] = max(widths[i], row[i].size());
        }
    }

    auto printSeparator = [&]() 
    {
        cout << "+";
        for (size_t w : widths) cout << string(w + 2, '-') << "+";
        cout << "\n";
    };

    auto printRow = [&](const vector<string>& cells) 
    {
        cout << "|";
        for (size_t i = 0; i < cells.size(); ++i) 
        {
            cout << " " << left << setw((int)widths[i]) << cells[i] << " |";
        }
        cout << "\n";
    };

    printSeparator();
    printRow(result.columnNames);
    printSeparator();
    for (const auto& row : result.rows) printRow(row);
    printSeparator();
    cout << result.message << "\n";
}

// ── Main REPL loop ────────────────────────────────────────────────────────────

int main(int argc, char** argv) {
    std::string dbFile = (argc > 1) ? argv[1] : "database.dbf";

    diskManager dm(dbFile);
    BufferPool  bp(128, &dm);   // 128 frames = 512KB cache
    Catalog     catalog(&bp);
    Executor    executor(catalog);

    std::cout << "Mini Database Engine — type SQL statements ending in ';'\n";
    std::cout << "Type 'exit' or 'quit' to leave.\n";
    std::cout << "Database file: " << dbFile << "\n\n";

    std::string line;
    std::string buffer;

    while (true) {
        std::cout << (buffer.empty() ? "db> " : "... ");
        if (!std::getline(std::cin, line)) break;

        std::string trimmed = line;
        // trim leading/trailing whitespace
        size_t start = trimmed.find_first_not_of(" \t\r\n");
        size_t end   = trimmed.find_last_not_of(" \t\r\n");
        trimmed = (start == std::string::npos) ? "" : trimmed.substr(start, end - start + 1);

        if (buffer.empty() && (trimmed == "exit" || trimmed == "quit")) break;
        if (trimmed.empty()) continue;

        buffer += line + " ";

        // Wait until we see a semicolon before parsing
        if (buffer.find(';') == std::string::npos) continue;

        try {
            Statement stmt = Parser(Lexer(buffer).tokenize()).parse();
            QueryResult result = executor.execute(stmt);
            printTable(result);
        } catch (const std::exception& e) {
            std::cout << "Error: " << e.what() << "\n";
        }

        buffer.clear();
    }

    bp.flushAll();
    std::cout << "\nGoodbye.\n";
    return 0;
}