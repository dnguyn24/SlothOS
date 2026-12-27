#include "uaccess.h"

#include "proc.h"
#include "utils.h"
#include "vm/mmu_regs.h"

int user_range_ok(const void* uaddr, uint64 n, bool write) {
  if (n == 0) {
    return true;
  }

  uintptr_t start = (uintptr_t)uaddr;
  if (!current_process || !current_process->pagetable || start < USER_MIN_VA ||
      start >= KERNEL_VIRTUAL_BASE || n > KERNEL_VIRTUAL_BASE - start) {
    return false;
  }

  uintptr_t end = start + n;
  const uint64 ap_mask = 3ULL << 6;

  for (uintptr_t va = PAGE_ALIGN_DOWN(start); va < end; va += PAGE_SIZE) {
    pt_entry_t* entry = pagetable_walk(current_process->pagetable, va);
    if (entry == nullptr) {
      return false;
    }

    uint64 ap = *entry & ap_mask;
    if (ap == DESC_AP_ALL_RW) {
      continue;
    }
    if (write || ap != DESC_AP_ALL_RO) {
      return false;
    }
  }

  return true;
}
int copy_from_user(void* kdst, const void* usrc, uint64 n) {
  if (!user_range_ok(usrc, n, false)) {
    return -1;
  }
  if (n != 0) {
    memcpy(kdst, usrc, n);
  }
  return 0;
}

int copy_to_user(void* udst, const void* ksrc, uint64 n) {
  if (!user_range_ok(udst, n, true)) {
    return -1;
  }
  if (n != 0) {
    memcpy(udst, ksrc, n);
  }
  return 0;
}

int copy_str_from_user(char* kdst, const char* usrc, size_t max) {
  uintptr_t start = (uintptr_t)usrc;

  for (size_t i = 0; i < max; i++) {
    if (i > (uintptr_t)-1 - start) {
      return -1;
    }

    const void* src = (const void*)(start + i);
    if (copy_from_user(&kdst[i], src, 1) != 0) {
      return -1;
    }
    if (kdst[i] == '\0') {
      return 0;
    }
  }
  return -1;
}
