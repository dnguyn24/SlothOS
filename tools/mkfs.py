#!/usr/bin/env python3

import argparse
import ctypes as C
import mmap
import os
import re
import sys
import tempfile
from pathlib import Path


# Read structures and constants from the existing kernel headers.

fs = Path(__file__).resolve().parents[1] / "kernel" / "fs"

header = re.sub(
    r"//[^\n]*|/\*.*?\*/",
    "",
    (fs / "myfs.h").read_text(),
    flags=re.S,
)

vfs = (fs / "vfs.h").read_text()

types = {
    "uint16": C.c_uint16,
    "uint32": C.c_uint32,
    "char": C.c_char,
}

macros = dict(
    re.findall(r"^#define[ \t]+(\w+)[ \t]+(.+)$", header, re.M)
)


def macro(name):
    value = macros[name].strip()

    # Handle expressions such as BLOCK_SIZE / sizeof(uint32).
    m = re.fullmatch(
        r"\((\w+)\s*/\s*sizeof\(([^)]+)\)\)",
        value,
    )

    if m:
        return macro(m[1]) // C.sizeof(types[m[2]])

    return int(value, 0)


def record(name):
    # Extract the fields of a C structure from myfs.h.
    body = re.search(
        rf"struct\s+{name}\s*\{{([^}}]*)\}}",
        header,
    )[1]

    fields = []

    for decl in body.split(";"):
        if not decl.strip():
            continue

        kind, field, count = re.fullmatch(
            r"\s*(\w+)\s+(\w+)(?:\[(\w+)\])?\s*",
            decl,
        ).groups()

        t = types[kind]

        if count:
            t = t * (
                int(count) if count.isdigit() else macro(count)
            )

        fields.append((field, t))

    cls = type(
        name,
        (C.LittleEndianStructure,),
        {"_fields_": fields},
    )

    # Check against the _Static_assert in myfs.h.
    size = re.search(
        rf"sizeof\(struct {name}\)\s*==\s*(\d+)",
        header,
    )[1]

    if C.sizeof(cls) != int(size):
        raise ValueError(f"wrong layout for struct {name}")

    types["struct " + name] = cls

    return cls


Super = record("superblock")
Inode = record("inode")
Entry = record("dir_entry")

B = macro("BLOCK_SIZE")
D = macro("NUM_DIRECT")

Indirect = types["uint32"].__ctype_le__ * macro("NUM_INDIRECT")

limit = (D + len(Indirect())) * B

V_FILE = int(re.search(r"\bV_FILE\s*=\s*(\d+)", vfs)[1])
V_DIR = int(re.search(r"\bV_DIR\s*=\s*(\d+)", vfs)[1])


def ceildiv(n, d):
    return (n + d - 1) // d


def layout(size):
    """Calculate the disk layout from fs-design.md."""

    if size % 512 or not (16 << 20) <= size <= (1 << 30):
        raise ValueError(
            "size must be 16 MiB to 1 GiB in whole sectors"
        )

    blocks = size // B
    count = blocks // 4

    # Block 0 contains the superblock.
    # Block 1 begins the block bitmap.
    imap = 1 + ceildiv(blocks, B * 8)

    # Inode table follows the inode bitmap.
    table = imap + ceildiv(count, B * 8)

    # Data blocks follow the inode table.
    data = table + ceildiv(count, macro("INODES_PER_BLOCK"))

    sb = Super(
        magic_num=macro("MAGIC_NUMBER"),
        inode_count=count,
        block_count=blocks,
        block_size=B,
        inode_start=table,
        block_bitmap_start=1,
        data_start=data,
    )

    return sb, imap


def build(img, root):
    sb, imap = layout(len(img))

    next_block = sb.data_start

    # Each item contains the host path, parent inode, and type.
    # The root directory receives inode 1.
    pending = [(root, 1, V_DIR)]

    def allocate(data):
        nonlocal next_block

        b = next_block

        if b >= sb.block_count:
            raise ValueError("no free blocks")

        next_block += 1

        img[b * B:b * B + len(data)] = data

        return b

    # Process directories and files in inode-number order.
    for ino, (path, parent, kind) in enumerate(pending, 1):
        node = Inode(type=kind, link_num=1)

        if kind == V_DIR:
            node.link_num = 2

            # Every directory starts with . and ..
            data = bytearray(
                bytes(Entry(ino, b"."))
                + bytes(Entry(parent, b".."))
            )

            with os.scandir(path) as entries:
                for e in sorted(entries, key=lambda e: e.name):

                    # Ignore hidden files and directories.
                    if e.name.startswith("."):
                        continue

                    if e.is_dir(follow_symlinks=False):
                        child = V_DIR
                        node.link_num += 1

                    elif e.is_file(follow_symlinks=False):
                        child = V_FILE

                    else:
                        # Ignore symbolic links and special files.
                        continue

                    name = os.fsencode(e.name)

                    if len(name) > macro("MAX_NAME_LEN"):
                        raise ValueError(
                            f"name too long: {e.path}"
                        )

                    if len(pending) + 1 >= sb.inode_count:
                        raise ValueError(
                            f"no free inodes for {e.path}"
                        )

                    pending.append((e.path, ino, child))

                    # The position in pending determines the
                    # child's inode number.
                    data.extend(
                        bytes(Entry(len(pending), name))
                    )

        else:
            with open(path, "rb") as f:
                data = f.read(limit + 1)

        if len(data) > limit:
            raise ValueError(f"too large: {path}")

        node.size = len(data)

        # Initially all indirect pointers are zero.
        extra = Indirect()

        for i, off in enumerate(range(0, len(data), B)):
            b = allocate(data[off:off + B])

            if i < D:
                node.blocks[i] = b
            else:
                extra[i - D] = b

        # Allocate the indirect block only if needed.
        if node.size > D * B:
            node.indirect = allocate(bytes(extra))

        # Write the inode into its location in the inode table.
        off = sb.inode_start * B + ino * C.sizeof(Inode)

        img[off:off + C.sizeof(Inode)] = bytes(node)

    # Inode zero is reserved.
    used = len(pending) + 1

    # Since this is a fresh filesystem, everything is allocated
    # sequentially. Set the first n bits of each bitmap.
    for start, n in (
        (sb.block_bitmap_start, next_block),
        (imap, used),
    ):
        length = ceildiv(n, 8)

        img[start * B:start * B + length] = (
            (1 << n) - 1
        ).to_bytes(length, "little")

    # Update the superblock free-space counters.
    sb.free_blocks = sb.block_count - next_block
    sb.free_inodes = sb.inode_count - used

    img[:C.sizeof(Super)] = bytes(sb)


def main():
    p = argparse.ArgumentParser()

    p.add_argument("image", type=Path)
    p.add_argument("--size", type=int, required=True)
    p.add_argument("--root", required=True)

    a = p.parse_args()

    layout(a.size)

    # Build a fresh zero-filled image. Replace the destination
    # only after successfully building the filesystem.
    with tempfile.TemporaryDirectory(
        dir=a.image.parent,
        prefix=".mkfs-",
    ) as tmp:

        path = Path(tmp) / "partition"

        with path.open("w+b") as f:
            f.truncate(a.size)

            with mmap.mmap(f.fileno(), a.size) as img:
                build(img, a.root)
                img.flush()

        os.replace(path, a.image)


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, OverflowError) as exc:
        sys.exit(f"mkfs: {exc}")