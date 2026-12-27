#ifndef _TLB_H
#define _TLB_H

#include "types.h"

// Flush cached translations after changing or removing a valid descriptor.
// See vm/tlb.S for the barrier and invalidation sequence.
//
// We map every page as global (nG = 0) and leave the ASID at 0, so these
// flush translations regardless of their ASID.

// Removes every cached EL1&0 translation from the TLB of every core.
void tlb_flush_all(void);

// Removes the cached translations for the page that contains virtual address
// va from the TLB of every core.
void tlb_flush_va(uint64 va);

#endif  // _TLB_H
