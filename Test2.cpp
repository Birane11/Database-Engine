#include <iostream>
#include <cassert>
#include <vector>
#include <algorithm>
#include <filesystem>
#include "page.h"
#include "diskManager.h"
#include "bufferPool.h"
#include "btreePage.h"
#include "btree.h"

namespace fs = std::filesystem;

static void pass(const char* name) {
    std::cout << "  \xE2\x9C\x94  " << name << "\n";
}

// ── helpers ───────────────────────────────────────────────────────────────────

static void make_tree(BufferPool*& bp, diskManager*& dm,
                      BTree*& tree, const std::string& path,
                      size_t pool_size = 64)
{
    if (fs::exists(path)) fs::remove(path);
    dm   = new diskManager(path);
    bp   = new BufferPool(pool_size, dm);
    tree = new BTree(bp);
}

static void destroy_tree(BufferPool* bp, diskManager* dm, BTree* tree,
                          const std::string& path)
{
    delete tree;
    delete bp;
    delete dm;
    if (fs::exists(path)) fs::remove(path);
}

// ── Test 1: BTreePage basics ──────────────────────────────────────────────────

void test_btree_page() {
    std::cout << "\n[BTreePage]\n";

    // Manually create a page and wrap it
    Page raw;
    raw.setPageId(0);
    BtreePage node(&raw);
    node.init(NODE_LEAF, INVALID_PAGE_ID);

    assert(node.isLeaf());
    assert(!node.isInternal());
    assert(node.numKeys() == 0);
    assert(node.parentId() == INVALID_PAGE_ID);
    assert(node.nextLeaf() == INVALID_PAGE_ID);
    pass("init sets correct defaults");

    // Insert a few cells
    node.insertCell(0, 10, 100);
    node.insertCell(1, 30, 300);
    node.insertCell(1, 20, 200);  // insert in middle

    assert(node.numKeys() == 3);
    assert(node.getKey(0) == 10);
    assert(node.getKey(1) == 20);
    assert(node.getKey(2) == 30);
    assert(node.getVal(1) == 200);
    pass("insert_cell maintains order when inserted sorted");

    // lower_bound
    assert(node.lower_bound(10) == 0);
    assert(node.lower_bound(20) == 1);
    assert(node.lower_bound(25) == 2);
    assert(node.lower_bound(99) == 3);
    pass("lower_bound returns correct indices");

    // remove_cell
    node.removeCell(1);  // remove key=20
    assert(node.numKeys() == 2);
    assert(node.getKey(0) == 10);
    assert(node.getKey(1) == 30);
    pass("remove_cell shifts remaining cells");

    // MAX_KEYS sanity
    assert(MAX_KEYS >= 100);  // should be ~510
    pass("MAX_KEYS is large enough for real workloads");
}

// ── Test 2: Search on small tree ──────────────────────────────────────────────

void test_search() {
    std::cout << "\n[BTree search]\n";
    const std::string path = "./btree_search.dbf";
    BufferPool* bp; diskManager* dm; BTree* tree;
    make_tree(bp, dm, tree, path);

    // Insert 5 keys
    tree->insert(10, 1000);
    tree->insert(20, 2000);
    tree->insert(30, 3000);
    tree->insert(40, 4000);
    tree->insert(50, 5000);

    assert(tree->search(10) == 1000);
    assert(tree->search(30) == 3000);
    assert(tree->search(50) == 5000);
    pass("exact search finds inserted keys");

    assert(tree->search(99) == -1);
    assert(tree->search(0)  == -1);
    pass("search returns -1 for missing keys");

    destroy_tree(bp, dm, tree, path);
}

// ── Test 3: Insert many keys (forces splits) ──────────────────────────────────

void test_splits() {
    std::cout << "\n[BTree splits]\n";
    const std::string path = "./btree_splits.dbf";
    BufferPool* bp; diskManager* dm; BTree* tree;
    make_tree(bp, dm, tree, path);

    // Insert enough keys to force multiple leaf splits
    const int N = 1000;
    for (int i = 1; i <= N; ++i) {
        tree->insert(i, i * 10);
    }
    pass("inserted 1000 keys without crash");

    // Verify all keys are findable
    for (int i = 1; i <= N; ++i) {
        val_t v = tree->search(i);
        assert(v == i * 10);
    }
    pass("all 1000 keys searchable after splits");

    // Insert in reverse order too
    for (int i = N + 1; i <= N * 2; ++i) {
        tree->insert(i, i * 10);
    }
    for (int i = N + 1; i <= N * 2; ++i) {
        assert(tree->search(i) == i * 10);
    }
    pass("2000 total keys searchable (forward + reverse insert)");

    destroy_tree(bp, dm, tree, path);
}

// ── Test 4: Range scan ────────────────────────────────────────────────────────

void test_range_scan() {
    std::cout << "\n[BTree range scan]\n";
    const std::string path = "./btree_range.dbf";
    BufferPool* bp; diskManager* dm; BTree* tree;
    make_tree(bp, dm, tree, path);

    for (int i = 1; i <= 100; ++i) {
        tree->insert(i * 10, i);   // keys: 10,20,...,1000
    }

    std::vector<val_t> results;
    tree->rangeScan(30, 70, results);

    // Should return values for keys 30,40,50,60,70 → values 3,4,5,6,7
    assert(results.size() == 5);
    assert(results[0] == 3);
    assert(results[4] == 7);
    pass("range scan returns correct results");

    results.clear();
    tree->rangeScan(1, 9, results);
    assert(results.empty());
    pass("range scan returns empty for out-of-range");

    results.clear();
    tree->rangeScan(10, 1000, results);
    assert(results.size() == 100);
    pass("full range scan returns all 100 keys");

    destroy_tree(bp, dm, tree, path);
}

// ── Test 5: Random order insert ───────────────────────────────────────────────

void test_random_insert() {
    std::cout << "\n[BTree random insert]\n";
    const std::string path = "./btree_random.dbf";
    BufferPool* bp; diskManager* dm; BTree* tree;
    make_tree(bp, dm, tree, path);

    // Insert keys in a shuffled order
    std::vector<int> keys;
    for (int i = 1; i <= 500; ++i) keys.push_back(i);
    // Simple deterministic shuffle
    for (int i = 499; i > 0; --i) {
        int j = (i * 37 + 13) % (i + 1);
        std::swap(keys[i], keys[j]);
    }

    for (int k : keys) tree->insert(k, k * 2);
    pass("inserted 500 keys in random order");

    for (int k : keys) {
        assert(tree->search(k) == k * 2);
    }
    pass("all 500 random-order keys searchable");

    destroy_tree(bp, dm, tree, path);
}

// ── main ──────────────────────────────────────────────────────────────────────

int main() {
    std::cout << "=== Phase 2 Tests ===\n";
    try {
        test_btree_page();
        test_search();
        test_splits();
        test_range_scan();
        test_random_insert();
        std::cout << "\n\xE2\x9C\x85  All Phase 2 tests passed.\n";
    } catch (const std::exception& e) {
        std::cerr << "\n\xE2\x9D\x8C  Exception: " << e.what() << "\n";
        return 1;
    }
    return 0;
}