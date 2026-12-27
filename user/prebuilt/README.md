# Precompiled programs

Place AArch64 ELF executables in this directory. The default build embeds
them in `kernel8.img` alongside programs compiled from source.

Programs must use the SlothOS system call ABI. See the [system call
numbers](../../kernel/syscall.h) and [user library](../lib/) for details.
