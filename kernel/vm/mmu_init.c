#include "vm/mmu_init.h"

#include "../limits.h"
#include "drivers/fb.h"
#include "mmu_switch.h"
#include "utils.h"
#include "vm/mmu_map.h"
#include "vm/mmu_regs.h"

pagetable_t kernel_pagetable = nullptr;

// Adds the kernel's mappings to the page table pagetable: everything that the
// kernel uses, whichever page table is on the CPU. That is the high map of the
// kernel image, its stacks, the kalloc() pool, and the framebuffer, and the
// peripherals at their physical addresses. It adds nothing that belongs to a
// process.
//
// pagetable_t pagetable: the page table to add the mappings to
//
// returns: 0 on success, or the (negative) error code of the first mapping
// that failed. Mappings that it added before that stay.
int mmu_map_kernel(pagetable_t pagetable) {
  int code = 0;
  const uint64 read_ex = DESC_KERN_PAGE_ATTR | DESC_AP_EL1_RO;
  const uint64 read_only = read_ex | DESC_NX_KERNEL;
  const uint64 read_write = DESC_KERN_PAGE_ATTR | DESC_NX_KERNEL;

  // Kernel code: EL1 can read and execute.
  vaddr_t start = (vaddr_t)kernel_begin;
  vaddr_t end = (vaddr_t)text_end;
  code = pagetable_add_range_mapping(
      pagetable, start, KERNEL_VIRT_TO_PHYS(start), end - start, read_ex);
  if (code != 0) {
    return code;
  }

  // Kernel read-only data: EL1 can read.
  start = (vaddr_t)text_end;
  end = (vaddr_t)rodata_end;
  code = pagetable_add_range_mapping(
      pagetable, start, KERNEL_VIRT_TO_PHYS(start), end - start, read_only);
  if (code != 0) {
    return code;
  }

  // Kernel data and BSS: EL1 can read and write.
  start = (vaddr_t)rodata_end;
  end = (vaddr_t)elf_executables_begin;
  code = pagetable_add_range_mapping(
      pagetable, start, KERNEL_VIRT_TO_PHYS(start), end - start, read_write);
  if (code != 0) {
    return code;
  }

  // Embedded user programs: the kernel reads these ELF bytes to load them.
  start = (vaddr_t)elf_executables_begin;
  end = (vaddr_t)kernel_image_end;
  code = pagetable_add_range_mapping(
      pagetable, start, KERNEL_VIRT_TO_PHYS(start), end - start, read_only);
  if (code != 0) {
    return code;
  }

  // Initial kernel stack: EL1 can read and write.
  start = (vaddr_t)kernel_image_end;
  end = KERNEL_PHYS_TO_VIRT(INITIAL_KERNEL_STACK);
  if (end <= start) {
    return -1;
  }
  code = pagetable_add_range_mapping(
      pagetable, start, KERNEL_VIRT_TO_PHYS(start), end - start, read_write);
  if (code != 0) {
    return code;
  }

  // proc kernel stacks
  vaddr_t stack_start = PAGE_ALIGN_DOWN((vaddr_t)KSTACKS_BASE);
  vaddr_t stack_end =
      PAGE_ALIGN_UP((vaddr_t)KSTACKS_BASE + NPROC * KSTACKS_SIZE);
  code = pagetable_add_range_mapping(
      pagetable, stack_start, KERNEL_VIRT_TO_PHYS(stack_start),
      stack_end - stack_start, DESC_KERN_PAGE_ATTR);
  if (code != 0) {
    return code;
  }

  // kalloc pool
  code = pagetable_add_range_mapping(
      pagetable, KERNEL_PHYS_TO_VIRT(KALLOC_BASE), KALLOC_BASE,
      KALLOC_LIMIT - KALLOC_BASE, DESC_KERN_PAGE_ATTR);
  if (code != 0) {
    return code;
  }

  // framebuffer
  const struct fb_info* fb = fb_get_info();
  if (fb->pixels != nullptr) {
    vaddr_t pixels = (vaddr_t)fb->pixels;
    uint64 bytes = (uint64)fb->pitch * fb->height * 2;
    vaddr_t start = PAGE_ALIGN_DOWN(pixels);
    vaddr_t end = PAGE_ALIGN_UP(pixels + bytes);

    int rc = pagetable_add_range_mapping(pagetable, start,
                                         KERNEL_VIRT_TO_PHYS(start),
                                         end - start, DESC_DEV_PAGE_ATTR);
    if (rc != 0) {
      return rc;
    }
  }

  // peripherals
  code = pagetable_add_range_mapping(
      pagetable, PERIPHERALS_BASE, PERIPHERALS_BASE,
      PERIPHERALS_LIMIT - PERIPHERALS_BASE + 1, DESC_DEV_PAGE_ATTR);
  if (code != 0) {
    return code;
  }
  code = pagetable_add_range_mapping(
      pagetable, ARM_LOCAL_PERIPHERALS_BASE, ARM_LOCAL_PERIPHERALS_BASE,
      ARM_LOCAL_PERIPHERALS_LIMIT - ARM_LOCAL_PERIPHERALS_BASE + 1,
      DESC_DEV_PAGE_ATTR);
  if (code != 0) {
    return code;
  }

  return pagetable_add_range_mapping(
      pagetable, KERNEL_PHYS_TO_VIRT(CANVASES_BASE), CANVASES_BASE,
      NPROC * CANVAS_SIZE, DESC_KERN_PAGE_ATTR | DESC_NX_KERNEL);
}

// Builds kernel_pagetable, and switches the MMU from the boot page table
// (vm/mmu_boot.S) to it. Needs the framebuffer's address, so it must run after
// fb_init(). Panics if it cannot build kernel_pagetable.
void mmu_init(void) {
  kernel_pagetable = pagetable_create();
  if (kernel_pagetable == nullptr) {
    panic("mmu_init: failed to create kernel page table");
  }

  int rc = mmu_map_kernel(kernel_pagetable);
  if (rc != 0) {
    panic("mmu_init: failed to map kernel, error code %d", rc);
  }

  mmu_switch_pagetable(mmu_ptr_to_pa(kernel_pagetable));
}