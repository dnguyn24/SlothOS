#include "elf.h"

#include "aarch64.h"
#include "kalloc.h"
#include "memlayout.h"
#include "mm.h"
#include "printf.h"
#include "proc.h"
#include "utils.h"
#include "vm/mmu_init.h"
#include "vm/mmu_macros.h"
#include "vm/mmu_map.h"
#include "vm/mmu_regs.h"
void print_elf_header(const struct elf_header* ehdr) {
  printf("ELF header:\r\n");

  // Print magic number
  printf("\tMagic:\t\t\t");
  for (int i = 0; i < EI_NIDENT; ++i) {
    printf("%x ", ehdr->e_ident[i]);
  }
  printf("\r\n");

  // Print class
  printf("\tClass:\t\t\t");
  switch (ehdr->e_ident[EI_CLASS]) {
    case ELFCLASSNONE: {
      printf("Invalid");
      break;
    }
    case ELFCLASS32: {
      printf("ELF32");
      break;
    }
    case ELFCLASS64: {
      printf("ELF64");
      break;
    }
    default: {
      printf("Unsupported");
    }
  }
  printf("\r\n");

  // Print Data
  printf("\tData:\t\t\t");
  switch (ehdr->e_ident[EI_DATA]) {
    case ELFDATANONE: {
      printf("Invalid");
      break;
    }
    case ELFDATA2LSB: {
      printf("Two's complement, little endian");
      break;
    }
    case ELFDATA2MSB: {
      printf("Two's complement, big endian");
      break;
    }
    default: {
      printf("Unsupported");
    }
  }
  printf("\r\n");

  // Print version
  printf("\tVersion:\t\t");
  switch (ehdr->e_ident[EI_VERSION]) {
    case EV_NONE: {
      printf("%c (invalid)", '0' + EV_NONE);
      break;
    }
    case EV_CURRENT: {
      printf("%c (current)", '0' + EV_CURRENT);
      break;
    }
    default: {
      printf("Unsupported");
    }
  }
  printf("\r\n");

  // Print type
  printf("\tType:\t\t\t");
  switch (ehdr->e_type) {
    case ET_NONE: {
      printf("No file type");
      break;
    }
    case ET_REL: {
      printf("REL (Relocatable file)");
      break;
    }
    case ET_EXEC: {
      printf("EXEC (Executable file)");
      break;
    }
    case ET_DYN: {
      printf("DYN (Shared object file)");
      break;
    }
    case ET_CORE: {
      printf("CORE (Core file)");
      break;
    }
    case ET_LOPROC: {
      printf("LOPROC (Processor-specific)");
      break;
    }
    case ET_HIPROC: {
      printf("HIPROC (Processor-specific)");
      break;
    }
    default: {
      printf("Unsupported");
    }
  }
  printf("\r\n");

  // Print machine
  printf("\tMachine:\t\t");
  switch (ehdr->e_machine) {
    case ET_NONE: {
      printf("No machine");
      break;
    }
    case EM_M32: {
      printf("AT&T WE 32100");
      break;
    }
    case EM_SPARC: {
      printf("SPARC");
      break;
    }
    case EM_386: {
      printf("Intel architecture");
      break;
    }
    case EM_68K: {
      printf("Motorola 68000");
      break;
    }
    case EM_88K: {
      printf("Motorola 88000");
      break;
    }
    case EM_860: {
      printf("Intel 80860");
      break;
    }
    case EM_MIPS: {
      printf("MIPS RS3000 Big-Endian");
      break;
    }
    case EM_MIPS_RS4_BE: {
      printf("MIPS RS4000 Big-Endian");
      break;
    }
    case EM_AARCH64: {
      printf("AArch64");
      break;
    }
    default: {
      printf("Reserved for future use");
    }
  }
  printf("\r\n");

  // Print entry
  printf("\tEntry point address:\t%p\r\n", (uint64)ehdr->e_entry);

  // Print program headers
  printf("\nProgram headers:\r\n");
  for (int i = 0, offset = ehdr->e_phoff; i < ehdr->e_phnum;
       ++i, offset += sizeof(struct elf_prog_header)) {
    print_elf_prog_header((struct elf_prog_header*)((char*)ehdr + offset));
  }
}

void print_elf_prog_header(const struct elf_prog_header* ephdr) {
  // Print segment type
  switch (ephdr->p_type) {
    case PT_NULL: {
      printf("\t- Unused segment");
      break;
    }
    case PT_LOAD: {
      printf("\t- Loadable segment");
      break;
    }
    case PT_DYNAMIC: {
      printf("\t- Dynamic linking information segment");
      break;
    }
    case PT_INTERP: {
      printf("\t- Path name to an interpreter");
      break;
    }
    case PT_NOTE: {
      printf("\t- Auxiliary information segment");
      break;
    }
    case PT_SHLIB: {
      printf("\t- Unspecified segment");
      break;
    }
    case PT_PHDR: {
      printf("\t- Program header segment");
      break;
    }
    case PT_LOPROC:
    case PT_HIPROC: {
      printf("\t- Processor-specific segment");
      break;
    }
    default: {
      printf("\t- Unsupported segment type");
    }
  }

  printf(": ");

  // Print offset + size
  printf("%x -- %x (%d)\r\n", ephdr->p_offset,
         ephdr->p_offset + ephdr->p_filesz, ephdr->p_filesz);
}

// Apply relocations present in the .dynamic section. Each relocation
// refers to an address of a global variable or function in the
// program.  For each address, we add the process' base address
// (pa_start), so it points to the correct address after loading
void apply_relocations(void* pa_start, struct elf_header* ehdr) {
  for (int i = 0, offset = ehdr->e_phoff; i < ehdr->e_phnum;
       ++i, offset += sizeof(struct elf_prog_header)) {
    struct elf_prog_header* ph =
        (struct elf_prog_header*)((char*)ehdr + offset);

    if (ph->p_type != PT_DYNAMIC) {
      continue;
    }

    // Walk the dynamic section to find the relocation table.
    uint64 rela_vaddr = 0;
    uint64 rela_size = 0;
    for (struct elf_dyn* dyn = (struct elf_dyn*)((char*)pa_start + ph->p_vaddr);
         dyn->d_tag != DT_NULL; dyn++) {
      if (dyn->d_tag == DT_RELA) {
        rela_vaddr = dyn->d_val;
      } else if (dyn->d_tag == DT_RELASZ) {
        rela_size = dyn->d_val;
      }
    }

    if (rela_vaddr == 0 || rela_size == 0) break;

    struct elf_rela* rela = (struct elf_rela*)((char*)pa_start + rela_vaddr);
    int nrela = rela_size / sizeof(struct elf_rela);

    for (int r = 0; r < nrela; r++) {
      uint32 type = ELF_R_TYPE(rela[r].r_info);
      if (type != R_AARCH64_RELATIVE) {
        panic("Unsupported relocation type: %d", type);
      }

      // Modify the address given by this relocation
      uint64* patch = (uint64*)((char*)pa_start + rela[r].r_offset);
      *patch = (uint64)pa_start + rela[r].r_addend;
    }

    return;  // Stop processing after .dynamic section is found (there is only
             // one)
  }
}

int load_elf(struct elf_header* ehdr, struct proc* p) {
  // Parse ELF header
  if (ehdr->e_ident[EI_MAG0] != ELFMAG0 || ehdr->e_ident[EI_MAG1] != ELFMAG1 ||
      ehdr->e_ident[EI_MAG2] != ELFMAG2 || ehdr->e_ident[EI_MAG3] != ELFMAG3) {
    return -1;
  }

  // Sanity checks
  if (ehdr->e_ident[EI_CLASS] != ELFCLASS64) {
    return -1;
  }
  if (ehdr->e_ident[EI_DATA] != ELFDATA2LSB) {
    return -1;
  }
  if (ehdr->e_machine != EM_AARCH64) {
    return -1;
  };

  pagetable_t top = pagetable_create();
  if (top == nullptr) {
    return -1;
  }

  if (mmu_map_kernel(top) != 0) {
    goto fail;
  }

  // Load program headers in memory
  bool found = false;
  struct elf_prog_header* ph;

  for (int i = 0, offset = ehdr->e_phoff; i < ehdr->e_phnum;
       ++i, offset += sizeof(struct elf_prog_header)) {
    ph = (struct elf_prog_header*)((char*)ehdr + offset);

    // Only load loadable segments
    if (ph->p_type != PT_LOAD) {
      continue;
    }

    // Sanity checks
    if (ph->p_memsz < ph->p_filesz) {
      goto fail;
    }

    if (ph->p_vaddr + ph->p_memsz < ph->p_vaddr) {
      goto fail;
    }

    vaddr_t va_start = ph->p_vaddr;
    vaddr_t va_end = ph->p_vaddr + ph->p_memsz;

    if (va_start < USER_MIN_VA || va_start >= USER_CANVAS_BASE ||
        ph->p_memsz > USER_CANVAS_BASE - va_start) {
      goto fail;
    }

    bool readable = (ph->p_flags & PF_R) != 0;
    bool writable = (ph->p_flags & PF_W) != 0;
    bool executable = (ph->p_flags & PF_X) != 0;

    if (writable && (executable || !readable)) {
      goto fail;
    }

    uint64 attr;
    if (writable) {
      attr = DESC_DATA_PAGE_ATTR;  // EL0 read/write, execution disabled
    } else {
      attr = DESC_DEFAULT_PAGE_ATTR | DESC_NX_KERNEL;
      attr |= readable ? DESC_AP_ALL_RO : DESC_AP_EL1_RO;
      if (!executable) {
        attr |= DESC_NX_USER;
      }
    }

    for (vaddr_t va = PAGE_ALIGN_DOWN(va_start); va < va_end; va += PAGE_SIZE) {
      void* page = kalloc();
      if (page == nullptr) {
        goto fail;
      }

      if (pagetable_add_mapping(top, va, mmu_ptr_to_pa(page), attr) != 0) {
        kfree(page);
        goto fail;
      }
    }

    const uint8* src = (const uint8*)ehdr + ph->p_offset;
    if (copy_to_address_space(top, va_start, src, ph->p_filesz) != 0) {
      goto fail;
    }

    found = true;
  }

  if (!found) {
    goto fail;
  }

  vaddr_t stack = USER_STACK_TOP - USER_STACK_SIZE;
  for (vaddr_t va = stack; va < USER_STACK_TOP; va += PAGE_SIZE) {
    void* page = kalloc();
    if (page == nullptr) {
      goto fail;
    }

    if (pagetable_add_mapping(top, va, mmu_ptr_to_pa(page),
                              DESC_DATA_PAGE_ATTR) != 0) {
      kfree(page);
      goto fail;
    }
  }

  // return the entry point of the loaded ELF, adjusted by the physical address
  // at which the process starts.
  context_t* context = (context_t*)((char*)p->kernel_stack - sizeof(context_t));
  memzero(context, sizeof(*context));

  context->elr_el1 = ehdr->e_entry;
  context->sp_el0 = USER_STACK_TOP;
  context->spsr_el1 = SPSR_USER;

  p->pagetable = top;
  p->context = context;
  p->entry = (void*)ehdr->e_entry;
  p->stack = (void*)USER_STACK_TOP;
  return 0;

fail:
  pagetable_destroy(top);
  return -1;
}
