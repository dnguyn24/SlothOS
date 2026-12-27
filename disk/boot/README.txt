Raspberry Pi 3 boot files for `make sdcard`

The build copies these files, disk/fat/ and kernel8.img to the FAT32
partition of sdcard.img. The second partition contains MyFS.

The Pi 3 needs the following files in this directory.

  bootcode.bin, start.elf, fixup.dat   the Pi 3's firmware
  config.txt                           the firmware's settings: load
                                       kernel8.img at 0x80000, turn on the
                                       UART, and use armstub.bin
  armstub.bin                          the code that the firmware runs
                                       before your kernel
  bcm2710-rpi-3-b.dtb,                 device trees for the Pi 3 B and B+
  bcm2710-rpi-3-b-plus.dtb             (the firmware loads one; your kernel
                                       does not use it)

Use matching firmware and configuration files for the Pi 3. Incorrect
boot files can prevent the kernel from starting or printing diagnostics.
