#include "mmu_map.h"

#include "kalloc.h"
#include "mmu_regs.h"
#include "types.h"
#include "utils.h"

// Allocates a zeroed page for a new page table.
//
// returns: the new table, or nullptr if no page is free.
pagetable_t pagetable_create(void) {
  void* page = kalloc();
  if (page == nullptr) {
    return nullptr;
  }
  memset(page, 0, PAGE_SIZE);
  return (pagetable_t)page;
}

// Maps one virtual page to one physical page, and allocates any missing
// tables on the way down.
//
// pagetable_t pagetable: the top-level page table to add the mapping to
// vaddr_t va: the virtual address of the page to map (page-aligned)
// paddr_t pa: the physical address of the page to map va to (page-aligned)
// uint64 attr: the descriptor attributes for the new last-level descriptor
//
// returns: 0 on success, or a negative error code if va is already mapped,
// if va or pa is invalid, or if a table cannot be allocated. On failure, the
// page table is unchanged.
int pagetable_add_mapping(pagetable_t pagetable, vaddr_t va, paddr_t pa,
                          uint64 attr) {
  if (!PAGE_ALIGNED(va) || !PAGE_ALIGNED(pa)) {
    return -1;
  }

  if ((va >> 48) != 0 || ((pa >> 48) != 0)) {
    return -1;
  }

  const int levels[] = {39, 30, 21, 12};
  pagetable_t current_table = pagetable;
  int count = 0;
  pt_entry_t* check = nullptr;
  pagetable_t tables[3];

  for (int i = 0; i < 3; i++) {
    int level = levels[i];
    uint64 index = (va >> level) & 0x1FF;
    pt_entry_t entry = current_table[index];

    if ((entry & DESC_VALID) == 0) {
      pagetable_t new_table = pagetable_create();
      if (new_table == nullptr) {
        while (count > 0) {
          count--;

          kfree(tables[count]);
        }
        return -1;
      }
      tables[count++] = new_table;

      if (check == nullptr) {
        check = &current_table[index];
      } else {
        current_table[index] = mmu_ptr_to_pa(new_table) | DESC_TABLE_ATTR;
      }

      current_table = new_table;
      continue;
    } else if ((entry & DESC_TABLE) == 0) {
      return -1;
    }

    current_table = mmu_pa_to_ptr(current_table[index] & DESC_ADDR_MASK);
  }

  int last_level = levels[3];
  uint64 last_index = (va >> last_level) & 0x1FF;
  if ((current_table[last_index] & DESC_VALID) != 0) {
    return -1;
  }
  current_table[last_index] = pa | attr;

  if (check != nullptr) {
    *check = mmu_ptr_to_pa(tables[0]) | DESC_TABLE_ATTR;
  }

  return 0;
}

// Maps a contiguous virtual range to a contiguous physical range.
//
// pagetable_t pagetable: the top-level page table to add the mappings to
// vaddr_t va: the virtual address where the range starts (page-aligned)
// paddr_t pa: the physical address where the range starts (page-aligned)
// uint64 size: the size of the range in bytes (a multiple of the page size)
// uint64 attr: the descriptor attributes for each new last-level descriptor
//
// returns: 0 on success, or a negative error code if any page in the range
// cannot be mapped.
int pagetable_add_range_mapping(pagetable_t pagetable, vaddr_t va, paddr_t pa,
                                uint64 size, uint64 attr) {
  if (size == 0 || !PAGE_ALIGNED(va) || !PAGE_ALIGNED(pa) ||
      (size % PAGE_SIZE) != 0) {
    return -1;
  }

  for (uint64 offset = 0; offset < size; offset += PAGE_SIZE) {
    int result =
        pagetable_add_mapping(pagetable, va + offset, pa + offset, attr);
    if (result != 0) {
      return result;
    }
  }
  return 0;
}

// Walks the page table to find the last-level descriptor for va.
//
// pagetable_t pagetable: the top-level page table to walk
// vaddr_t va: the virtual address to look up
//
// returns: a pointer to the last-level descriptor for va, or nullptr if va is
// not mapped. To change the mapping, write a new descriptor through this
// pointer, then flush the TLB entry for va.
vaddr_t* pagetable_walk(pagetable_t pagetable, vaddr_t va) {
  if ((va >> 48) != 0) {
    return nullptr;
  }

  const int levels[] = {39, 30, 21, 12};
  pagetable_t current_table = pagetable;

  for (int i = 0; i < 4; i++) {
    int level = levels[i];
    uint64 index = (va >> level) & 0x1FF;
    pt_entry_t entry = current_table[index];

    if ((entry & (DESC_VALID | DESC_TABLE)) != (DESC_VALID | DESC_TABLE)) {
      return nullptr;
    }
    if (i == 3) {
      return (vaddr_t*)&current_table[index];
    }
    current_table = mmu_pa_to_ptr(entry & DESC_ADDR_MASK);
  }
  return nullptr;
}

// Translates a virtual address into a physical address.
//
// pagetable_t pagetable: the top-level page table to translate with
// vaddr_t va: the virtual address to translate (any byte, not just the start
//            of a page)
// paddr_t* pa: where to store the physical address that va maps to
//
// returns: 0 on success, or a negative error code if va is not mapped.
int pagetable_translate(pagetable_t pagetable, vaddr_t va, paddr_t* pa) {
  vaddr_t* desc = pagetable_walk(pagetable, va);
  if (desc == nullptr) {
    return -1;
  }
  *pa = (*desc & DESC_ADDR_MASK) | (va & PAGE_MASK);
  return 0;
}

int copy_to_address_space(pagetable_t pagetable, uint64 va, const void* src,
                          uint64 n) {
  const uint8* source = src;

  while (n > 0) {
    paddr_t pa;
    if (pagetable_translate(pagetable, va, &pa) != 0) {
      return -1;
    }

    // Copy at most the bytes left in this destination page.
    uint64 chunk = PAGE_SIZE - (va & PAGE_MASK);
    if (chunk > n) {
      chunk = n;
    }

    memcpy(mmu_pa_to_ptr(pa), source, chunk);
    va += chunk;
    source += chunk;
    n -= chunk;
  }
  return 0;
}

static void destroy_level(pagetable_t table, unsigned level, vaddr_t base) {
  static const unsigned shift[] = {39, 30, 21, 12};

  for (uint64 i = 0; i < TABLE_ENTRIES; ++i) {
    pt_entry_t entry = table[i];

    if ((entry & (DESC_VALID | DESC_TABLE)) != (DESC_VALID | DESC_TABLE)) {
      continue;
    }

    paddr_t pa = entry & DESC_ADDR_MASK;
    vaddr_t va = base + (i << shift[level]);

    if (level < 3) {
      destroy_level(mmu_pa_to_ptr(pa), level + 1, va);
    } else if (va < KERNEL_VIRTUAL_BASE && is_kalloc_page(pa)) {
      kfree(mmu_pa_to_ptr(pa));
    }
  }

  kfree(table);
}

void pagetable_destroy(pagetable_t top) {
  if (top != nullptr) {
    destroy_level(top, 0, 0);
  }
}
