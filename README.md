# SlothOS

SlothOS is a small 64-bit operating system for the Raspberry Pi 3 Model B, written in C and AArch64 assembly. It boots into a serial shell where you can inspect processes, work with files on a virtual SD card, and launch graphical programs side by side.

## Run in QEMU

You'll need GNU Make, Python 3, an AArch64 GCC toolchain with binutils and support for `-std=gnu2x`, and `qemu-system-aarch64` with the `raspi3b` machine.

The [Makefile](Makefile) looks for `aarch64-elf-` tools on macOS, `aarch64-linux-gnu-` tools on x86-64 Linux, and native tools on AArch64 Linux. Set `TOOLPREFIX` if your toolchain uses a different prefix.

Run this command from the repository root.

```sh
make qemu
```

This builds the kernel and user programs, creates `sd.img` on the first run, and starts QEMU in your terminal. After the memory tests and boot messages, the `/>` prompt means the shell is ready.

```text
/> ps
PID  PPID  NAME                 STATE
0    -     idle                 RUNNABLE
1    -     sterm                RUNNING
/> ls /fat
Long-file-name-example.txt
MixedCase.TXT
docs
readme.txt
slides
/> echo Hello from SlothOS > /note
/> cat /note
Hello from SlothOS
```

Type `help` for the command list. To quit QEMU, press **Ctrl+A**, release both keys, then press **X**.

### Try the graphics demos

Start QEMU with `make qemu-fb` to open a display window. Use the serial shell in the original terminal to launch two demos.

```text
/> logo &
/> clock &
/> ps
```

The `&` keeps the shell available while the sloth logo and clock run in separate windows. The [compositor](kernel/compositor.c) combines up to four programs' drawing surfaces into a double-buffered framebuffer.

## How it works

- **Boot and memory.** [Startup assembly](kernel/boot.S) brings core 0 into the kernel at ARM exception level EL1 and enables the MMU. The [virtual memory code](kernel/vm/) gives each process its own page table.
- **Processes.** The [kernel](kernel/kernel.c) initializes devices and mounts the filesystems. [Initialization](kernel/init.c) starts `idle` and the [serial shell](user/sterm.c). Timer interrupts drive a preemptive [round-robin scheduler](kernel/scheduling.c).
- **User programs.** The build embeds ELF executables in the kernel image. To add a program, create `user/demo.c` with an `int main(void)` entry point, rebuild with `make qemu`, and type `demo` at the prompt. The [user library](user/lib/) provides startup code and wrappers for [system calls](kernel/syscall.h).
- **Storage.** The [virtual filesystem](kernel/fs/) presents two writable partitions as one directory tree. [MyFS](kernel/fs/myfs.h), SlothOS's inode-based filesystem, uses 4 KiB blocks and mounts at `/`. FAT32 mounts at `/fat`. The [image tools](tools/) populate them from [disk/root](disk/root/) and [disk/fat](disk/fat/), respectively.

QEMU saves file changes in `sd.img` across runs. **Rebuilding the image discards those changes.** This happens when you run `make newdisk`, run `make clean` and rebuild, or change an input that triggers an image rebuild. Put files you want in every fresh image under `disk/root/` or `disk/fat/`.

## Testing and debugging

| Command | Where to run it | What it does |
| --- | --- | --- |
| `fstest` | SlothOS shell | Exercises file and directory operations on both partitions. |
| `make qemu FS_SELFTEST=5` | Host terminal | Tests the SD driver, block cache, filesystems, and path handling before the shell starts. |
| `make fsck` | Host terminal after exiting QEMU | Checks a copy of the root partition from `sd.img` for inconsistencies. |
| `make test-fsck` | Host terminal | Tests the checker against clean and deliberately damaged images. |
| `make qemu-gdb` | Host terminal | Starts QEMU paused and waits for GDB on port 1234. |

The level 5 self-test fills the root partition, then removes its test files. Let it finish before quitting QEMU. For a shorter check that skips the full-disk test, use `make qemu FS_SELFTEST=3`.

After starting `make qemu-gdb`, open a second terminal in the repository root and run `gdb -nx -x .gdbinit` or `gdb-multiarch -nx -x .gdbinit` with AArch64 and Python support. The [GDB script](.gdbinit) connects to QEMU and loads symbols. Use `break kernel_main` and `continue` to stop at the C entry point.

## Raspberry Pi hardware

`make sdcard` builds a separate `sdcard.img` for a physical Pi. It requires additional boot files in `disk/boot/`, including `bootcode.bin`, `start.elf`, and `armstub.bin`. See the [boot file checklist](disk/boot/README.txt) before building the image. QEMU runs without these files.

## License

[MIT](LICENSE) © 2026 Dat Nguyen
