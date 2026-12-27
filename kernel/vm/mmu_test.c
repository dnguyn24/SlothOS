#include "vm/mmu_test.h"

#include "kalloc.h"
#include "printf.h"
#include "vm/mmu_map.h"
#include "vm/mmu_regs.h"
#include "vm/mmu_test_synth.h"

static void report(const char* name, bool pass) {
  printf("%s: %s\r\n", pass ? "PASS" : "FAIL", name);
}

// Only call this on trees that these tests allocated.
// At level 3, the entries hold example data PAs. Only free the table itself.
static void free_test_tree(pagetable_t table, int level) {
  if (level < 3) {
    for (int i = 0; i < 512; i++) {
      pt_entry_t entry = table[i];
      if ((entry & DESC_TABLE_ATTR) == DESC_TABLE_ATTR) {
        free_test_tree(mmu_pa_to_ptr(entry & DESC_ADDR_MASK), level + 1);
      }
    }
  }
  kfree(table);
}

static bool mapping_matches(pagetable_t top, vaddr_t va, bool mapped,
                            pt_entry_t expected_desc, paddr_t expected_pa) {
  pt_entry_t* slot = pagetable_walk(top, va);
  paddr_t actual_pa = 0;
  int rc = pagetable_translate(top, va, &actual_pa);

  if (!mapped) {
    return slot == nullptr && rc < 0;
  }
  return slot != nullptr && *slot == expected_desc && rc == 0 &&
         actual_pa == expected_pa;
}

static void test_mappings(void) {
  static const struct {
    vaddr_t va;
    paddr_t pa;
    uint64 attr;
    uint64 new_tables;
    const char* name;
  } pages[] = {
      {0x4000, 0x120000, DESC_DATA_PAGE_ATTR, 3, "first page"},
      {0x5000, 0x350000, DESC_CODE_PAGE_ATTR, 0, "same leaf table"},
      {0x204000, 0x670000, DESC_DATA_PAGE_ATTR, 1, "new leaf table"},
      {0x40004000, 0x280000, DESC_CODE_PAGE_ATTR, 2, "new 1 GiB region"},
      {0x8000004000ULL, 0x910000, DESC_KERN_PAGE_ATTR, 3, "new root slot"},
  };
  const uint64 n = sizeof(pages) / sizeof(pages[0]);

  pagetable_t top = pagetable_create();
  report("create top-level table", top != nullptr);
  if (top == nullptr) return;

  for (uint64 i = 0; i < n; i++) {
    uint64 before = kalloc_nfree();
    int rc =
        pagetable_add_mapping(top, pages[i].va, pages[i].pa, pages[i].attr);
    uint64 after = kalloc_nfree();
    report(pages[i].name, rc == 0 && before == after + pages[i].new_tables);
  }

  // Read back after all inserts so we catch a later mapping overwriting one.
  for (uint64 i = 0; i < n; i++) {
    pt_entry_t desc = pages[i].pa | pages[i].attr;
    bool pass = true;

    for (uint64 offset = 0; offset < PAGE_SIZE; offset++) {
      if (!mapping_matches(top, pages[i].va + offset, true, desc,
                           pages[i].pa + offset)) {
        pass = false;
        break;
      }
    }
    printf("%s: readback, %s\r\n", pass ? "PASS" : "FAIL", pages[i].name);
  }

  report("unmapped neighbor", mapping_matches(top, 0x6000, false, 0, 0));
  free_test_tree(top, 0);
}

static void test_rejection(const char* name, vaddr_t va, paddr_t pa) {
  const vaddr_t original_va = 0x4000;
  const paddr_t original_pa = 0x120000;

  pagetable_t top = pagetable_create();
  if (top == nullptr) {
    report(name, false);
    return;
  }

  int setup =
      pagetable_add_mapping(top, original_va, original_pa, DESC_DATA_PAGE_ATTR);
  if (setup != 0) {
    report(name, false);
    free_test_tree(top, 0);
    return;
  }

  uint64 before = kalloc_nfree();
  int rc = pagetable_add_mapping(top, va, pa, DESC_CODE_PAGE_ATTR);
  uint64 after = kalloc_nfree();

  bool original_ok = mapping_matches(
      top, original_va, true, original_pa | DESC_DATA_PAGE_ATTR, original_pa);
  // The invalid cases use addresses that could accidentally map 0x8000
  // if the implementation silently drops misaligned or high bits.
  bool neighbor_empty = mapping_matches(top, 0x8000, false, 0, 0);

  report(name, rc < 0 && before == after && original_ok && neighbor_empty);
  free_test_tree(top, 0);
}

static void test_synthetic(void) {
  const struct synth_pt_case* cases;
  uint64 ncases;
  pagetable_t top = mmu_test_generate_synth_pt(&cases, &ncases);

  for (uint64 i = 0; i < ncases; i++) {
    const struct synth_pt_case* c = &cases[i];
    report(c->what, mapping_matches(top, c->va, c->mapped, c->desc, c->pa));
  }
  // The stencil owns this tree. Its tables stay allocated.
}

void mmu_run_tests(void) {
  test_synthetic();
  test_mappings();
  test_rejection("duplicate VA", 0x4000, 0x350000);
  test_rejection("unaligned VA", 0x8001, 0x350000);
  test_rejection("unaligned PA", 0x8000, 0x350001);
  test_rejection("VA bit 48 set", (1ULL << 48) | 0x8000, 0x350000);
  test_rejection("VA bit 63 set", (1ULL << 63) | 0x8000, 0x350000);
}
