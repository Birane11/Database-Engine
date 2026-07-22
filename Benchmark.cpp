#include <iostream>
#include <chrono>
#include <vector>
#include <string>
#include <random>
#include <filesystem>
#include <iomanip>
#include <algorithm>

#include "Lexer.h"
#include "Parser.h"
#include "Catalog.h"
#include "Executor.h"
#include "diskManager.h"
#include "bufferPool.h"
#include "btree.h"

namespace fs = std::filesystem;
using Clock = std::chrono::high_resolution_clock;

// ── Helper: run SQL through the full pipeline ─────────────────────────────────

static QueryResult run(Executor& exec, const std::string& sql) 
{
    Statement stmt = Parser(Lexer(sql).tokenize()).parse();
    return exec.execute(stmt);
}

static double elapsedMs(Clock::time_point start) {
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

// ── Benchmark 1: Bulk INSERT throughput ───────────────────────────────────────

static void benchInsert(int n) {
    const std::string path = "./bench_insert.dbf";
    if (fs::exists(path)) fs::remove(path);

    diskManager dm(path);
    BufferPool  bp(256, &dm);   // 1MB buffer pool
    Catalog     catalog(&bp);
    Executor    exec(catalog);

    run(exec, "CREATE TABLE bench (id INT, name TEXT, score INT)");

    auto start = Clock::now();
    for (int i = 0; i < n; ++i) 
    {
        std::string sql = "INSERT INTO bench VALUES (" + std::to_string(i) +
                          ", 'user" + std::to_string(i) + "', " +
                          std::to_string(i % 100) + ")";
        run(exec, sql);
    }
    double ms = elapsedMs(start);
    bp.flushAll();

    std::cout << std::left  << std::setw(28) << "Bulk INSERT (full pipeline)"
              << std::right << std::setw(8)  << n << " rows  "
              << std::fixed << std::setprecision(2)
              << std::setw(9) << ms << " ms  "
              << std::setw(10) << (n / (ms / 1000.0)) << " rows/sec\n";

    fs::remove(path);
}

// ── Benchmark 2: SELECT * full scan ───────────────────────────────────────────

static void benchFullScan(int n) {
    const std::string path = "./bench_scan.dbf";
    if (fs::exists(path)) fs::remove(path);

    diskManager dm(path);
    BufferPool  bp(256, &dm);
    Catalog     catalog(&bp);
    Executor    exec(catalog);

    run(exec, "CREATE TABLE bench (id INT, name TEXT, score INT)");
    for (int i = 0; i < n; ++i) 
    {
        std::string sql = "INSERT INTO bench VALUES (" + std::to_string(i) +
                          ", 'user" + std::to_string(i) + "', " +
                          std::to_string(i % 100) + ")";
        run(exec, sql);
    }

    auto start = Clock::now();
    QueryResult r = run(exec, "SELECT * FROM bench");
    double ms = elapsedMs(start);

    std::cout << std::left  << std::setw(28) << "SELECT * (full scan)"
              << std::right << std::setw(8)  << r.rows.size() << " rows  "
              << std::fixed << std::setprecision(2)
              << std::setw(9) << ms << " ms  "
              << std::setw(10) << (r.rows.size() / (ms / 1000.0)) << " rows/sec\n";

    bp.flushAll();
    fs::remove(path);
}

// ── Benchmark 3: WHERE filter scan ────────────────────────────────────────────

static void benchFilterScan(int n) {
    const std::string path = "./bench_filter.dbf";
    if (fs::exists(path)) fs::remove(path);

    diskManager dm(path);
    BufferPool  bp(256, &dm);
    Catalog     catalog(&bp);
    Executor    exec(catalog);

    run(exec, "CREATE TABLE bench (id INT, name TEXT, score INT)");
    for (int i = 0; i < n; ++i) 
    {
        std::string sql = "INSERT INTO bench VALUES (" + std::to_string(i) +
                          ", 'user" + std::to_string(i) + "', " +
                          std::to_string(i % 100) + ")";
        run(exec, sql);
    }

    auto start = Clock::now();
    QueryResult r = run(exec, "SELECT id, name FROM bench WHERE score = 42");
    double ms = elapsedMs(start);

    std::cout << std::left  << std::setw(28) << "SELECT WHERE score=42"
              << std::right << std::setw(8)  << r.rows.size() << " rows  "
              << std::fixed << std::setprecision(2)
              << std::setw(9) << ms << " ms  "
              << std::setw(10) << (n / (ms / 1000.0)) << " scanned/sec\n";

    bp.flushAll();
    fs::remove(path);
}

// ── Benchmark 4: Raw B+ Tree insert/search (bypassing SQL layer) ─────────────

static void benchBTree(int n) 
{
    const std::string path = "./bench_btree.dbf";
    if (fs::exists(path)) fs::remove(path);

    {
        diskManager dm(path);
        BufferPool  bp(256, &dm);
        BTree       tree(&bp);

        // Insert n random keys
        std::vector<int> keys(n);
        for (int i = 0; i < n; ++i) keys[i] = i;
        std::mt19937 rng(42);
        std::shuffle(keys.begin(), keys.end(), rng);

        auto start = Clock::now();
        for (int k : keys) tree.insert(k, k * 10);
        double insertMs = elapsedMs(start);

        std::cout << std::left  << std::setw(28) << "B+Tree insert (random order)"
                  << std::right << std::setw(8)  << n << " keys  "
                  << std::fixed << std::setprecision(2)
                  << std::setw(9) << insertMs << " ms  "
                  << std::setw(10) << (n / (insertMs / 1000.0)) << " keys/sec\n";

        // Point lookups
        start = Clock::now();
        int found = 0;
        for (int k : keys) {
            if (tree.search(k) == k * 10) found++;
        }
        double searchMs = elapsedMs(start);

        std::cout << std::left  << std::setw(28) << "B+Tree point lookup"
                  << std::right << std::setw(8)  << found << " keys  "
                  << std::fixed << std::setprecision(2)
                  << std::setw(9) << searchMs << " ms  "
                  << std::setw(10) << (n / (searchMs / 1000.0)) << " lookups/sec\n";

        // Range scan
        start = Clock::now();
        std::vector<val_t> results;
        tree.rangeScan(0, n / 2, results);
        double rangeMs = elapsedMs(start);

        std::cout << std::left  << std::setw(28) << "B+Tree range scan (half)"
                  << std::right << std::setw(8)  << results.size() << " keys  "
                  << std::fixed << std::setprecision(2)
                  << std::setw(9) << rangeMs << " ms  "
                  << std::setw(10) << (results.size() / (rangeMs / 1000.0)) << " keys/sec\n";

        bp.flushAll();
    }

    fs::remove(path);
}

// ── Benchmark 5: Buffer pool hit rate under different pool sizes ─────────────

static void benchBufferPool() 
{
    std::cout << "\nBuffer pool size impact (1000 inserts, then full scan):\n";

    for (size_t poolSize : {4, 16, 64, 256}) 
    {
        const std::string path = "./bench_pool_" + std::to_string(poolSize) + ".dbf";
        if (fs::exists(path)) fs::remove(path);

        diskManager dm(path);
        BufferPool  bp(poolSize, &dm);
        Catalog     catalog(&bp);
        Executor    exec(catalog);

        run(exec, "CREATE TABLE bench (id INT, name TEXT, score INT)");
        for (int i = 0; i < 1000; ++i) 
        {
            std::string sql = "INSERT INTO bench VALUES (" + std::to_string(i) +
                              ", 'user" + std::to_string(i) + "', " +
                              std::to_string(i % 100) + ")";
            run(exec, sql);
        }

        auto start = Clock::now();
        run(exec, "SELECT * FROM bench");
        double ms = elapsedMs(start);

        std::cout << "  pool_size=" << std::setw(4) << poolSize
                  << " (" << std::setw(4) << (poolSize * 4) << " KB)  "
                  << "scan time: " << std::fixed << std::setprecision(3)
                  << ms << " ms\n";

        bp.flushAll();
        fs::remove(path);
    }
}

// ── main ──────────────────────────────────────────────────────────────────────

int main(int argc, char** argv) 
{
    int n = (argc > 1) ? std::stoi(argv[1]) : 5000;

    std::cout << "=== Database Engine Benchmarks ===\n";
    std::cout << "Workload size: " << n << " rows\n\n";

    benchInsert(n);
    benchFullScan(n);
    benchFilterScan(n);
    std::cout << "\n";
    benchBTree(n);

    benchBufferPool();

    std::cout << "\nDone.\n";
    return 0;
}