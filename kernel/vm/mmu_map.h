#ifndef _MMU_MAP_H
#define _MMU_MAP_H

#include "types.h"

// A page table (at any level): a pointer to its 512 descriptors.
typedef uint64 pt_entry_t;
typedef pt_entry_t* pagetable_t;
typedef uint64 vaddr_t;  // a virtual address
typedef uint64 paddr_t;  // a physical address

// Add more typedefs here, if you find them useful (for example, for virtual
// and physical addresses).

// Declare your page table functions here. Write a comment for each one that
// says what it does, what its arguments mean, what it returns, and in which
// cases it fails. Your API needs functions that:
//
// 1. create a page table;
// 2. map one virtual page to one physical page, allocating any missing tables
//    on the way down, and rejecting duplicate and invalid mappings;
// 3. map a contiguous range of virtual pages to contiguous physical pages;
// 4. walk a page table to find the last-level descriptor for a virtual
//    address; and
// 5. translate a virtual address into a physical address.

// Allocates a zeroed page for a new page table.
//
// returns: the new table, or nullptr if no page is free.
pagetable_t pagetable_create(void);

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
                          uint64 attr);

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
                                uint64 size, uint64 attr);

// Walks the page table to find the last-level descriptor for va.
//
// pagetable_t pagetable: the top-level page table to walk
// vaddr_t va: the virtual address to look up
//
// returns: a pointer to the last-level descriptor for va, or nullptr if va is
// not mapped. To change the mapping, write a new descriptor through this
// pointer, then flush the TLB entry for va.
vaddr_t* pagetable_walk(pagetable_t pagetable, vaddr_t va);

// Translates a virtual address into a physical address.
//
// pagetable_t pagetable: the top-level page table to translate with
// vaddr_t va: the virtual address to translate (any byte, not just the start
//            of a page)
// paddr_t* pa: where to store the physical address that va maps to
//
// returns: 0 on success, or a negative error code if va is not mapped.
int pagetable_translate(pagetable_t pagetable, vaddr_t va, paddr_t* pa);

int copy_to_address_space(pagetable_t pagetable, uint64 va, const void* src,
                          uint64 n);

void pagetable_destroy(pagetable_t pagetable);

#endif  // _MMU_MAP_H
