#include <iostream>
#include <cassert>
#include <vector>
#include <string>
#include <filesystem>
#include <algorithm>
#include "page.h"
#include "diskManager.h"
#include "bufferPool.h"
#include "AST.h"
#include "Tuple.h"
#include "HeapPage.h"
#include "HeapFile.h"

namespace fs = std::filesystem;

static void pass(const char* name) {
    std::cout << "  \xE2\x9C\x94  " << name << "\n";
}

// ── Test 1: Tuple serialization ──────────────────────────────────────────────

void test_tuple() {
    std::cout << "\n[Tuple]\n";

    std::vector<ColumnDef> schema = {
        {"id",   DataType::INT},
        {"name", DataType::TEXT},
        {"age",  DataType::INT}
    };

    std::vector<std::string> values = {"42", "Alice", "30"};
    auto bytes = Tuple::serialize(values, schema);

    // 4 (id) + 4 (name len) + 5 (name "Alice") + 4 (age) = 17 bytes
    assert(bytes.size() == 17);
    pass("serialize produces correct byte count");

    auto decoded = Tuple::deserialize(bytes.data(), bytes.size(), schema);
    assert(decoded.size() == 3);
    assert(decoded[0] == "42");
    assert(decoded[1] == "Alice");
    assert(decoded[2] == "30");
    pass("deserialize round-trips correctly");

    // Empty string
    values = {"1", "", "0"};
    bytes = Tuple::serialize(values, schema);
    decoded = Tuple::deserialize(bytes.data(), bytes.size(), schema);
    assert(decoded[1] == "");
    pass("empty string field round-trips correctly");

    // Long string
    std::string longStr(200, 'x');
    values = {"99", longStr, "1"};
    bytes = Tuple::serialize(values, schema);
    decoded = Tuple::deserialize(bytes.data(), bytes.size(), schema);
    assert(decoded[1] == longStr);
    pass("long string field round-trips correctly");

    // Schema mismatch throws
    bool threw = false;
    try {
        Tuple::serialize({"1", "2"}, schema); // only 2 values, schema has 3
    } catch (const std::exception&) {
        threw = true;
    }
    assert(threw);
    pass("serialize throws on schema/value count mismatch");
}

// ── Test 2: HeapPage basics ───────────────────────────────────────────────────

void test_heap_page() {
    std::cout << "\n[HeapPage]\n";

    Page raw;
    raw.setPageId(0);
    HeapPage heap(&raw);
    heap.init();

    assert(heap.numSlots() == 0);
    assert(heap.freeSpaceOffset() == PAGE_SIZE);
    pass("init sets correct defaults");

    // Insert a few tuples
    std::string a = "hello";
    std::string b = "world!!";
    std::string c = "x";

    slot_id_t s0 = heap.insertTuple(a.data(), (uint16_t)a.size());
    slot_id_t s1 = heap.insertTuple(b.data(), (uint16_t)b.size());
    slot_id_t s2 = heap.insertTuple(c.data(), (uint16_t)c.size());

    assert(s0 == 0 && s1 == 1 && s2 == 2);
    assert(heap.numSlots() == 3);
    pass("insertTuple returns sequential slot ids");

    // Read them back
    uint16_t len;
    const char* d0 = heap.getTuple(s0, len);
    assert(std::string(d0, len) == "hello");

    const char* d1 = heap.getTuple(s1, len);
    assert(std::string(d1, len) == "world!!");

    const char* d2 = heap.getTuple(s2, len);
    assert(std::string(d2, len) == "x");
    pass("getTuple returns correct data for each slot");

    // Delete one
    assert(heap.deleteTuple(s1) == true);
    assert(heap.isDeleted(s1) == true);
    assert(heap.getTuple(s1, len) == nullptr);
    pass("deleteTuple marks slot as tombstone");

    // Double delete fails
    assert(heap.deleteTuple(s1) == false);
    pass("deleting an already-deleted slot returns false");

    // Out of range
    assert(heap.getTuple(99, len) == nullptr);
    assert(heap.deleteTuple(99) == false);
    pass("out-of-range slot access handled safely");

    // Fill the page
    int count = 0;
    std::string filler(50, 'z');
    while (heap.canFit((uint16_t)filler.size())) {
        slot_id_t s = heap.insertTuple(filler.data(), (uint16_t)filler.size());
        assert(s != INVALID_SLOT_ID);
        count++;
        if (count > 200) break; // safety
    }
    assert(count > 0);

    // Now it should refuse
    slot_id_t overflow = heap.insertTuple(filler.data(), (uint16_t)filler.size());
    assert(overflow == INVALID_SLOT_ID);
    pass("page correctly reports full when out of space");
}

// ── Test 3: HeapFile single page ──────────────────────────────────────────────

void test_heap_file_basic() {
    std::cout << "\n[HeapFile basic]\n";

    const std::string path = "./heapfile_basic.dbf";
    if (fs::exists(path)) fs::remove(path);

    {
        diskManager dm(path);
        BufferPool bp(16, &dm);
        HeapFile hf(&bp);

        std::vector<ColumnDef> schema = {
            {"id",   DataType::INT},
            {"name", DataType::TEXT}
        };

        RID r0 = hf.insertTuple(Tuple::serialize({"1", "Alice"}, schema));
        RID r1 = hf.insertTuple(Tuple::serialize({"2", "Bob"}, schema));
        RID r2 = hf.insertTuple(Tuple::serialize({"3", "Carol"}, schema));

        assert(r0.pageId == r1.pageId && r1.pageId == r2.pageId); // same page
        assert(r0.slotId == 0 && r1.slotId == 1 && r2.slotId == 2);
        pass("inserts land on the same page when there's room");

        // Read back
        std::vector<char> buf;
        assert(hf.getTuple(r1, buf));
        auto vals = Tuple::deserialize(buf.data(), buf.size(), schema);
        assert(vals[0] == "2");
        assert(vals[1] == "Bob");
        pass("getTuple returns correct row");

        // Delete and verify
        assert(hf.deleteTuple(r1));
        assert(!hf.getTuple(r1, buf)); // deleted, should fail
        pass("deleteTuple removes row from retrieval");

        bp.flushAll();
    }

    fs::remove(path);
}

// ── Test 4: HeapFile multi-page + scan ────────────────────────────────────────

void test_heap_file_scan() {
    std::cout << "\n[HeapFile scan + multi-page]\n";

    const std::string path = "./heapfile_scan.dbf";
    if (fs::exists(path)) fs::remove(path);

    {
        diskManager dm(path);
        BufferPool bp(16, &dm);
        HeapFile hf(&bp);

        std::vector<ColumnDef> schema = {
            {"id",   DataType::INT},
            {"name", DataType::TEXT}
        };

        // Insert enough rows to span multiple pages
        const int N = 300;
        for (int i = 0; i < N; ++i) {
            std::string name = "user_" + std::to_string(i);
            hf.insertTuple(Tuple::serialize({std::to_string(i), name}, schema));
        }

        assert(hf.numPages() > 1);
        pass("inserting many rows spans multiple pages");

        // Scan all and verify
        int seen = 0;
        std::vector<int> foundIds;
        hf.scanAll([&](const RID&, const std::vector<char>& data) {
            auto vals = Tuple::deserialize(data.data(), data.size(), schema);
            foundIds.push_back(std::stoi(vals[0]));
            seen++;
        });

        assert(seen == N);
        pass("scanAll visits every inserted row");

        // Verify all ids 0..N-1 present (order may vary across pages but
        // within a page insertion order is preserved)
        std::sort(foundIds.begin(), foundIds.end());
        for (int i = 0; i < N; ++i) assert(foundIds[i] == i);
        pass("all row values are correct after scan");

        bp.flushAll();
    }

    fs::remove(path);
}

// ── Test 5: Tombstones skipped during scan ────────────────────────────────────

void test_scan_skips_deleted() {
    std::cout << "\n[HeapFile scan skips deleted]\n";

    const std::string path = "./heapfile_tombstone.dbf";
    if (fs::exists(path)) fs::remove(path);

    {
        diskManager dm(path);
        BufferPool bp(16, &dm);
        HeapFile hf(&bp);

        std::vector<ColumnDef> schema = { {"id", DataType::INT} };

        std::vector<RID> rids;
        for (int i = 0; i < 10; ++i) {
            rids.push_back(hf.insertTuple(Tuple::serialize({std::to_string(i)}, schema)));
        }

        // Delete every even-indexed row
        for (int i = 0; i < 10; i += 2) {
            hf.deleteTuple(rids[i]);
        }

        int seen = 0;
        hf.scanAll([&](const RID&, const std::vector<char>& data) {
            auto vals = Tuple::deserialize(data.data(), data.size(), schema);
            int id = std::stoi(vals[0]);
            assert(id % 2 == 1); // only odd ids should remain
            seen++;
        });

        assert(seen == 5);
        pass("scanAll skips tombstoned rows");

        bp.flushAll();
    }

    fs::remove(path);
}

// ── main ──────────────────────────────────────────────────────────────────────

int main() {
    std::cout << "=== Phase 4 Tests ===\n";
    try {
        test_tuple();
        test_heap_page();
        test_heap_file_basic();
        test_heap_file_scan();
        test_scan_skips_deleted();
        std::cout << "\n\xE2\x9C\x85  All Phase 4 tests passed.\n";
    } catch (const std::exception& e) {
        std::cerr << "\n\xE2\x9D\x8C  Exception: " << e.what() << "\n";
        return 1;
    }
    return 0;
}