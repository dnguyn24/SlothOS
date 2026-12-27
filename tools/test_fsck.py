#!/usr/bin/env python3

import ctypes as C
import subprocess
import sys
import tempfile
from pathlib import Path

sys.dont_write_bytecode = True

# Reuse structures and constants from myfs.h.
import mkfs as m


def run(tool, *args):
    """Run mkfs.py or fsck.py and capture its output."""

    script = Path(m.__file__).with_name(tool)

    return subprocess.run(
        [sys.executable, "-B", script, *args],
        capture_output=True,
        text=True,
        timeout=30,
    )


def damage(img, case):
    """Deliberately violate a filesystem invariant."""

    # from_buffer allows changes directly to the image.
    sb = m.Super.from_buffer(img)

    _, imap = m.layout(len(img))

    def inode(number):
        offset = (
            sb.inode_start * m.B
            + number * C.sizeof(m.Inode)
        )

        return m.Inode.from_buffer(img, offset)

    def clear_bit(start, number):
        offset = start * m.B + number // 8

        img[offset] &= ~(1 << (number % 8))

    def free_block(number):
        clear_bit(sb.block_bitmap_start, number)
        sb.free_blocks += 1

    # Read the root directory.
    # Our test directory fits in one direct block.
    root = inode(1)

    start = root.blocks[0] * m.B

    entries = {}

    for pos in range(0, root.size, C.sizeof(m.Entry)):
        entry = m.Entry.from_buffer(img, start + pos)

        entries[entry.name] = entry

    # Find the two regular files using their directory entries.
    a = inode(entries[b"a"].inode)
    b = inode(entries[b"b"].inode)

    # Invariant 1:
    # Free block count must match the block bitmap.
    if case == "wrong free block count":
        sb.free_blocks += 1

    # Invariant 4:
    # Free inode count must match the inode bitmap.
    elif case == "wrong free inode count":
        sb.free_inodes += 1

    # Invariant 3:
    # Link counts must match actual directory references.
    elif case == "wrong link count":
        a.link_num += 1

    # Invariant 5:
    # A directory cannot contain duplicate filenames.
    elif case == "duplicate name":
        entries[b"b"].name = b"a"

    # Invariant 2:
    # Every directory entry must name an allocated inode.
    elif case == "entry names free inode":
        # Mark the empty file's inode as free while keeping
        # its directory entry.
        clear_bit(imap, entries[b"empty"].inode)

        # Keep the free inode counter consistent.
        sb.free_inodes += 1

    # Invariant 6:
    # Two files cannot reference the same data block.
    elif case == "shared data block":
        # Free b's original block to avoid an unrelated leak.
        free_block(b.blocks[0])

        # Make both files reference the same block.
        b.blocks[0] = a.blocks[0]

    # A block referenced by an inode must be allocated.
    elif case == "used block marked free":
        free_block(a.blocks[0])

    # Every directory must have a .. entry.
    elif case == "missing dotdot":
        # Inode zero indicates a deleted directory entry.
        entries[b".."].inode = 0

        # Keep the actual reference count consistent.
        root.link_num -= 1

    else:
        raise ValueError(f"unknown test {case}")


def test(case, message):
    """Create a fresh filesystem and run one test."""

    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp) / "root"
        root.mkdir()

        # Create two nonempty files and one empty file.
        (root / "a").write_bytes(b"A")
        (root / "b").write_bytes(b"B")
        (root / "empty").touch()

        image = Path(tmp) / "part.img"

        # Create a fresh 16 MiB filesystem.
        result = run(
            "mkfs.py",
            image,
            "--size",
            str(16 << 20),
            "--root",
            root,
        )

        if result.returncode != 0:
            raise RuntimeError(
                f"mkfs failed: {result.stderr}"
            )

        # Leave the clean test image undamaged.
        if message is not None:
            img = bytearray(image.read_bytes())

            damage(img, case)

            image.write_bytes(img)

        # Run fsck on the partition image.
        result = run("fsck.py", image)

        # Clean filesystem should return 0.
        # Damaged filesystem should return 1.
        expected = 0 if message is None else 1

        output = result.stdout + result.stderr

        if result.returncode != expected or "Traceback" in output:
            raise RuntimeError(
                f"expected exit {expected}, "
                f"got {result.returncode}: {output}"
            )

        # Check that fsck reported the intended damage.
        if message is not None and message not in output:
            raise RuntimeError(
                f"expected {message!r}, got {output!r}"
            )


def main():
    # Each test contains the type of damage and part of the
    # expected error message from your existing fsck.py.
    cases = [
        ("clean image", None),
        ("wrong free block count", "free_blocks is"),
        ("wrong free inode count", "free_inodes is"),
        ("wrong link count", "links but"),
        ("duplicate name", "repeats b'a'"),
        ("entry names free inode", "names unused inode"),
        ("shared data block", "reused by inodes"),
        ("used block marked free", "uses free block"),
        ("missing dotdot", "incorrect '..'"),
    ]

    failed = False

    for case, message in cases:
        try:
            test(case, message)

        except Exception as exc:
            failed = True

            print(
                f"FAIL {case} - "
                f"{' '.join(str(exc).splitlines())}"
            )

        else:
            print(f"PASS {case}")

    return int(failed)


if __name__ == "__main__":
    sys.exit(main())