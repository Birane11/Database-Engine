#include <iostream>
#include <cassert>
#include <cstring>
#include <filesystem>
#include "page.h"
#include "diskManager.h"
#include "BufferPool.h"
 
namespace fs = std::filesystem;
 
// ── helpers ──────────────────────────────────────────────────────────────────
 
static void pass(const char* name) {
    std::cout << "  ✓  " << name << "\n";
}
 
// ── Test 1: Page basics ───────────────────────────────────────────────────────
 
void test_page() {
    std::cout << "\n[Page]\n";
 
    Page p;
    assert(p.pageId()   == INVALID_PAGE_ID);
    assert(p.isDirty()  == false);
    assert(p.pinCount() == 0);
    pass("default state");
 
    p.setPageId(42);
    p.setDirty(true);
    p.pin(); p.pin();
    assert(p.pageId()   == 42);
    assert(p.isDirty()  == true);
    assert(p.pinCount() == 2);
    p.unpin();
    assert(p.pinCount() == 1);
    pass("setters and pin/unpin");
 
    // Write to raw data
    std::strcpy(p.data(), "hello database");
    assert(std::string(p.data()) == "hello database");
    pass("raw data write/read");
 
    p.reset();
    assert(p.pageId()   == INVALID_PAGE_ID);
    assert(p.pinCount() == 0);
    assert(p.data()[0]   == 0);
    pass("reset clears everything");
}

void test_disk_manager() {
    std::cout << "\n[DiskManager]\n";
    const std::string path = "C:/Users/biran/projects/Database Engine/test_db.dbf";
    if (fs::exists(path)) fs::remove(path);
 
    {
        diskManager dm(path);
        assert(dm.pageCount() == 0);
        pass("opens empty file");
 
        page_id_t p0 = dm.allocatePage();
        page_id_t p1 = dm.allocatePage();
        assert(p0 == 0 && p1 == 1);
        assert(dm.pageCount() == 2);
        pass("allocate_page increments counter");
 
        // Write distinct patterns to each page
        char buf[PAGE_SIZE];
        std::memset(buf, 0xAA, PAGE_SIZE);
        dm.writePage(p0, buf);
        std::memset(buf, 0xBB, PAGE_SIZE);
        dm.writePage(p1, buf);
        pass("write_page succeeds");
 
        // Read them back and verify
        char rbuf[PAGE_SIZE];
        dm.readPage(p0, rbuf);
        for (int i = 0; i < PAGE_SIZE; ++i) assert((unsigned char)rbuf[i] == 0xAA);
        dm.readPage(p1, rbuf);
        for (int i = 0; i < PAGE_SIZE; ++i) assert((unsigned char)rbuf[i] == 0xBB);
        pass("read_page returns correct data");
    }
 
    // Reopen and verify persistence
    {
        diskManager dm2(path);
        assert(dm2.pageCount() == 2);
        char rbuf[PAGE_SIZE];
        dm2.readPage(0, rbuf);
        for (int i = 0; i < PAGE_SIZE; ++i) assert((unsigned char)rbuf[i] == 0xAA);
        pass("data persists across reopen");
    }
 
    fs::remove(path);
}

void test_buffer_pool() {
    std::cout << "\n[BufferPool]\n";
    const std::string path = "C:/Users/biran/projects/Database Engine/test_bp.dbf";
    if (fs::exists(path)) fs::remove(path);

    diskManager dm(path);
    BufferPool bp(4, &dm);

    // ── Allocate 3 pages ──────────────────────────────────────────
    page_id_t id0, id1, id2;
    Page* pg0 = bp.newPage(&id0);
    Page* pg1 = bp.newPage(&id1);
    Page* pg2 = bp.newPage(&id2);

    assert(pg0 && pg1 && pg2);
    assert(id0 == 0 && id1 == 1 && id2 == 2);
    pass("new_page creates pages with sequential ids");

    std::strcpy(pg0->data(), "page zero");
    std::strcpy(pg1->data(), "page one");
    std::strcpy(pg2->data(), "page two");

    bp.unpinPage(id0, true);
    bp.unpinPage(id1, true);
    bp.unpinPage(id2, true);
    pass("unpin_page succeeds");

    std::cout << "  DEBUG after unpin: free=" << bp.freeFrames() << "\n";

    // ── Force eviction ────────────────────────────────────────────
    page_id_t id3, id4, id5, id6;
    Page* pg3 = bp.newPage(&id3); bp.unpinPage(id3, false);
    Page* pg4 = bp.newPage(&id4); bp.unpinPage(id4, false);
    Page* pg5 = bp.newPage(&id5); bp.unpinPage(id5, false);
    Page* pg6 = bp.newPage(&id6); bp.unpinPage(id6, false);
    (void)pg3; (void)pg4; (void)pg5; (void)pg6;
    pass("pool handles eviction without crash");

    std::cout << "  DEBUG after eviction block: free=" << bp.freeFrames() << "\n";
    std::cout << "  DEBUG ids in pool should be id3=" << id3
              << " id4=" << id4 << " id5=" << id5 << " id6=" << id6 << "\n";

    // ── Reload evicted page ───────────────────────────────────────
    Page* reloaded = bp.findPage(id0);
    std::cout << "  DEBUG reloaded id0: " << (reloaded ? "ok" : "null") << "\n";
    assert(reloaded != nullptr);
    assert(std::string(reloaded->data()) == "page zero");
    bp.unpinPage(id0, false);
    pass("evicted dirty page is flushed and re-fetchable with correct data");

    std::cout << "  DEBUG after reload: free=" << bp.freeFrames() << "\n";

    // ── Pin exhaustion test ───────────────────────────────────────
    // At this point pool contains 4 pages — find out which ones
    // by fetching id3..id6 one at a time and watching for null
    page_id_t dummy;

    Page* a = bp.findPage(id3);
    std::cout << "  DEBUG findPage(id3=" << id3 << "): " << (a ? "ok" : "null")
              << "  free=" << bp.freeFrames() << "\n";

    Page* b = bp.findPage(id4);
    std::cout << "  DEBUG findPage(id4=" << id4 << "): " << (b ? "ok" : "null")
              << "  free=" << bp.freeFrames() << "\n";

    Page* c = bp.findPage(id5);
    std::cout << "  DEBUG findPage(id5=" << id5 << "): " << (c ? "ok" : "null")
              << "  free=" << bp.freeFrames() << "\n";

    Page* d = bp.findPage(id6);
    std::cout << "  DEBUG findPage(id6=" << id6 << "): " << (d ? "ok" : "null")
              << "  free=" << bp.freeFrames() << "\n";

    // Only assert the ones that succeeded
    int pinned = (a ? 1 : 0) + (b ? 1 : 0) + (c ? 1 : 0) + (d ? 1 : 0);
    std::cout << "  DEBUG total pinned frames: " << pinned
              << " / 4  free=" << bp.freeFrames() << "\n";

    assert(pinned == 4); // all 4 frames must be pinned for the exhaustion test to work
    Page* should_fail = bp.newPage(&dummy);
    std::cout << "  DEBUG newPage when full: " << (should_fail ? "ok (WRONG)" : "null (correct)") << "\n";
    assert(should_fail == nullptr);
    pass("new_page returns nullptr when all frames pinned");

    // ── Cleanup ───────────────────────────────────────────────────
    if (a) bp.unpinPage(id3, false);
    if (b) bp.unpinPage(id4, false);
    if (c) bp.unpinPage(id5, false);
    if (d) bp.unpinPage(id6, false);
    bp.flushAll();

    fs::remove(path);
}

int main() {
    std::cout << "=== Phase 1 Tests ===\n";
    try {
        test_page();
        test_disk_manager();
        test_buffer_pool();
        std::cout << "\n✅  All tests passed.\n";
    } catch (const std::exception& e) {
        std::cerr << "\n❌  Exception: " << e.what() << "\n";
        return 1;
    }
    return 0;
}
 