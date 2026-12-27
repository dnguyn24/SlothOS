#!/usr/bin/env python3

import argparse
import ctypes as C
import mmap
import os
import sys

from collections import Counter, defaultdict

sys.dont_write_bytecode = True

# Reuse the definitions read from myfs.h and vfs.h.
import mkfs as m


def check(img, dump=False):
    B = m.B

    expected, imap = m.layout(len(img))
    sb = m.Super.from_buffer_copy(img)

    failed = False

    def error(msg):
        nonlocal failed

        failed = True
        print(f"fsck: {msg}", file=sys.stderr)

    # Check the superblock.

    if dump:
        print("Superblock")

    for field, _ in m.Super._fields_:
        value = getattr(sb, field)

        if dump:
            print(f"  {field} = {value}")

        want = getattr(expected, field)

        # Free-space counters are checked against the bitmaps below.
        if field not in ("free_blocks", "free_inodes"):
            if value != want:
                error(f"{field} is {value}, expected {want}")

    # Use the expected layout for offsets. A damaged superblock
    # must never cause an out-of-bounds read.

    def allocated(start, count, field):
        bits = img[
            start * B:start * B + m.ceildiv(count, 8)
        ]

        used = {
            i
            for i in range(count)
            if bits[i // 8] & (1 << (i % 8))
        }

        free = count - len(used)

        if getattr(sb, field) != free:
            error(
                f"{field} is {getattr(sb, field)}, "
                f"bitmap gives {free}"
            )

        return used

    # Invariants 1 and 4.
    # Free block and inode counts must match their bitmaps.

    blocks = allocated(
        expected.block_bitmap_start,
        expected.block_count,
        "free_blocks",
    )

    used = allocated(
        imap,
        expected.inode_count,
        "free_inodes",
    )

    if 0 not in used:
        error("reserved inode 0 is free")

    # Read every allocated inode.

    nodes = {}

    for i in sorted(used - {0}):
        off = (
            expected.inode_start * B
            + i * C.sizeof(m.Inode)
        )

        nodes[i] = m.Inode.from_buffer_copy(img, off)

    if 1 not in nodes or nodes[1].type != m.V_DIR:
        error("root inode 1 is missing or is not a directory")

    # Track block ownership, directory references, and parents.

    owners = {}
    refs = Counter()
    children = defaultdict(list)

    parents = {1: 1}
    up = {}

    def claim(b, i):
        # A file block must belong to the data region.
        if not expected.data_start <= b < expected.block_count:
            error(f"inode {i} has invalid block {b}")
            return False

        # Invariant 6.
        # No two block pointers should refer to the same block.
        if b in owners:
            error(
                f"block {b} reused by inodes "
                f"{owners[b]} and {i}"
            )
            return False

        owners[b] = i

        if b not in blocks:
            error(f"inode {i} uses free block {b}")

        return True

    def directory(i, pieces):
        names = {}

        for b, length in pieces:
            step = C.sizeof(m.Entry)

            for pos in range(0, length - step + 1, step):
                e = m.Entry.from_buffer_copy(
                    img,
                    b * B + pos,
                )

                j = e.inode
                name = e.name

                # An inode number of zero means a deleted entry.
                if j == 0:
                    continue

                if not name or b"/" in name:
                    error(
                        f"directory {i} has invalid name {name!r}"
                    )

                # Invariant 5.
                # Names must be unique within a directory.
                if name in names:
                    error(
                        f"directory {i} repeats {name!r}"
                    )

                names[name] = j

                # Invariant 2.
                # Every directory entry must reference an
                # allocated inode.
                if j not in nodes:
                    error(
                        f"directory {i} entry {name!r} "
                        f"names unused inode {j}"
                    )
                    continue

                # Count all references, including . and ..
                refs[j] += 1

                if name in (b".", b".."):
                    continue

                children[i].append((name, j))

                if nodes[j].type == m.V_DIR:
                    if j in parents:
                        error(
                            f"directory {j} has multiple "
                            "parent entries"
                        )
                    else:
                        parents[j] = i

        if names.get(b".") != i:
            error(
                f"directory {i} has missing or incorrect '.'"
            )

        # Check .. after all parent relationships are known.
        up[i] = names.get(b"..")

    # Check each allocated inode and its block pointers.

    if dump:
        print("\nInodes")

    for i, node in nodes.items():
        if node.type not in (m.V_FILE, m.V_DIR):
            error(
                f"inode {i} has invalid type {node.type}"
            )

        if node.size > m.limit:
            error(f"inode {i} exceeds maximum size")

        need = m.ceildiv(node.size, B)

        # Start with the direct block pointers.
        ptrs = list(node.blocks)

        # Read the single-indirect block if present.
        if node.indirect:
            if need <= m.D:
                error(
                    f"inode {i} has an unnecessary "
                    "indirect block"
                )

            if claim(node.indirect, i):
                extra = m.Indirect.from_buffer_copy(
                    img,
                    node.indirect * B,
                )

                ptrs.extend(extra)

        elif need > m.D:
            error(
                f"inode {i} is missing its indirect block"
            )

        pieces = []

        for k, b in enumerate(ptrs):
            if k >= need:
                if b:
                    error(
                        f"inode {i} has block {b} "
                        f"past EOF at index {k}"
                    )

            elif claim(b, i):
                length = min(B, node.size - k * B)
                pieces.append((b, length))

        if dump:
            print(
                f"  {i} type={node.type}"
                f" links={node.link_num}"
                f" size={node.size}"
                f" indirect={node.indirect}"
                f" blocks={ptrs[:need]}"
            )

        if node.type == m.V_DIR:
            if node.size % C.sizeof(m.Entry):
                error(
                    f"directory {i} ends in a partial entry"
                )

            directory(i, pieces)

    # Metadata blocks must always be allocated.

    for b in range(expected.data_start):
        if b not in blocks:
            error(f"metadata block {b} marked free")

    # Find allocated data blocks that nobody owns.

    for b in sorted(blocks):
        if b >= expected.data_start and b not in owners:
            error(f"allocated block {b} has no owner")

    # Invariant 3.
    # Compare stored link counts with actual references.

    for i, node in nodes.items():
        if node.link_num != refs[i]:
            error(
                f"inode {i} has {node.link_num} links "
                f"but {refs[i]} references"
            )

        if node.type == m.V_FILE and refs[i] != 1:
            error(
                f"file {i} must have exactly one reference"
            )

        if node.type == m.V_DIR:
            if i not in parents or up[i] != parents[i]:
                error(
                    f"directory {i} has no parent "
                    "or incorrect '..'"
                )

    # Walk the directory tree from root.
    # Track visited inodes to avoid infinite loops if corrupted.

    seen = set()
    stack = [(b"/", 1, 0)]

    if dump:
        print("\nDirectory tree")

    while stack:
        name, i, depth = stack.pop()

        if dump:
            print(
                "  " * min(depth, 64)
                + f"{ascii(os.fsdecode(name))} [{i}]"
            )

        if i in seen or i not in nodes:
            continue

        seen.add(i)

        for child, j in reversed(children.get(i, [])):
            stack.append((child, j, depth + 1))

    # Every allocated inode should be reachable from root.

    for i in sorted(nodes.keys() - seen):
        error(f"inode {i} is unreachable from root")

    return int(failed)


def main():
    p = argparse.ArgumentParser()

    p.add_argument("image")
    p.add_argument("--dump", action="store_true")

    a = p.parse_args()

    # Open the partition image read-only.
    with open(a.image, "rb") as f:
        size = os.fstat(f.fileno()).st_size

        m.layout(size)

        with mmap.mmap(
            f.fileno(),
            size,
            access=mmap.ACCESS_READ,
        ) as img:
            return check(img, a.dump)


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, ValueError, OverflowError) as exc:
        sys.exit(f"fsck: {exc}")