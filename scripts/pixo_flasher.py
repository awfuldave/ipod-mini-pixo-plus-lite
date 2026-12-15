#!/usr/bin/env python3
"""Flash this repo's firmware build onto an iPod mini 2nd Gen from macOS.

No `ipodpatcher` and no patch files: the firmware is built from YOUR iPod's own dump.

  1. find the iPod's firmware partition (Mac-formatted iPods: `Apple_MDFW`)
  2. read it with `dd` and keep a timestamped backup
  3. build the firmware from that dump with scripts/build_enhanced_141.py
     (the build refuses anything that is not stock Apple 1.4.1 for the mini 2G; if the iPod
     already runs a build from here, a stock_*.bin or earlier backup in the backup folder is
     used as the build input)
  4. ask for explicit confirmation, unmount the iPod, write the image with `dd`
  5. read it back and compare, then eject the iPod so it restarts; on mismatch it stays
     connected and the exact restore command is printed

Put the iPod in Disk Mode or let it mount normally, charge it, and run from a terminal:

    .venv/bin/python scripts/pixo_flasher.py

`sudo` is invoked only for the raw `dd` reads/writes, so it asks for your password there.

Usage:  pixo_flasher.py [--partition /dev/diskNsM] [--backup-dir DIR] [--stock DUMP.bin]
                        [--features LIST] [--add FEATURES] [--dry-run] [--yes]
        pixo_flasher.py --restore BACKUP.bin [--partition /dev/diskNsM]
        pixo_flasher.py --to-stock [--ipsw iPod_7.1.4.1.ipsw] [--partition /dev/diskNsM] [--dry-run]

--to-stock puts Apple's unmodified 1.4.1 system image back on an iPod mini 2G that runs a
same-size modified 1.4.1 (for example a Now Playing layout mod), taking the system image from
Apple's own iPod_7.1.4.1.ipsw and leaving the rest of the firmware partition as it is.

A Windows-formatted (FAT32) iPod has no `Apple_MDFW` partition; pass its firmware partition
(the first, ~40 MB one) with --partition, or restore the built .ipsw with Finder instead.
"""

from __future__ import annotations

import argparse
import datetime as dt
import glob
import hashlib
import os
import plistlib
import re
import struct
import subprocess
import sys
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BUILD_SCRIPT = ROOT / "scripts" / "build_enhanced_141.py"
DEFAULT_BACKUP_DIR = ROOT / "build" / "ipod-backups"
MIN_PARTITION = 8 * 1024 * 1024
MAX_PARTITION = 64 * 1024 * 1024
HEADER_MAGIC = b"]ih["  # Apple firmware image header at 0x100
DEFAULT_IPSW = ROOT / "baselines" / "iPod_7.1.4.1.ipsw"
DIR_OFFSET = 0x4200  # first !ATA directory record (osos)
OSOS_DEV = 0x4400
OSOS_FILE_OFFSET = 0x4600
STOCK_OSOS_LEN = 0x33EC40
STOCK_OSOS_SHA256 = "346504450c5201a632cafa38312093fc04b402b4ca37c79d7ca4a4167bb8f34d"


class Abort(Exception):
    pass


def sha(b: bytes) -> str:
    return hashlib.sha256(b).hexdigest()


# --------------------------------------------------------------------------- partition access
class Partition:
    """The iPod firmware partition: a raw disk slice (via sudo dd) or, for tests, a plain file."""

    def __init__(self, node: str, size: int, whole: str | None, is_file: bool = False):
        self.node, self.size, self.whole, self.is_file = node, size, whole, is_file

    @property
    def raw(self) -> str:
        return self.node if self.is_file else self.node.replace("/dev/disk", "/dev/rdisk")

    def read(self) -> bytes:
        if self.is_file:
            data = Path(self.node).read_bytes()
        else:
            cmd = ["sudo", "dd", f"if={self.raw}", "bs=1m"]
            print("  $ " + " ".join(cmd))
            r = subprocess.run(cmd, stdout=subprocess.PIPE)
            if r.returncode != 0:
                raise Abort(f"Reading {self.raw} failed (exit {r.returncode}).")
            data = r.stdout
        if len(data) != self.size:
            raise Abort(f"Read {len(data):,} B from {self.raw}, expected {self.size:,} B.")
        return data

    def write(self, data: bytes) -> None:
        if len(data) != self.size:
            raise Abort(f"Image is {len(data):,} B but the partition is {self.size:,} B. Nothing written.")
        if self.is_file:
            Path(self.node).write_bytes(data)
            return
        cmd = ["sudo", "dd", f"of={self.raw}", "bs=1m"]
        print("  $ " + " ".join(cmd))
        r = subprocess.run(cmd, input=data)
        if r.returncode != 0:
            raise Abort(f"Writing {self.raw} failed (exit {r.returncode}). Do NOT disconnect; retry or --restore.")
        subprocess.run(["sync"])

    def unmount(self) -> None:
        if self.is_file or not self.whole:
            return
        cmd = ["diskutil", "unmountDisk", self.whole]
        print("  $ " + " ".join(cmd))
        if subprocess.run(cmd).returncode != 0:
            raise Abort(f"Could not unmount {self.whole}. Close anything using the iPod and try again.")


    def eject(self) -> bool:
        """Eject the whole iPod so it leaves "Do not disconnect" and restarts. True when ejected."""
        if self.is_file or not self.whole:
            return False
        cmd = ["diskutil", "eject", self.whole]
        print("  $ " + " ".join(cmd))
        return subprocess.run(cmd).returncode == 0


def _diskutil_plist(*args: str) -> dict:
    r = subprocess.run(["diskutil", *args], stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if r.returncode != 0:
        raise Abort(f"diskutil {' '.join(args)} failed: {r.stderr.decode(errors='replace').strip()}")
    return plistlib.loads(r.stdout)


def find_partition(explicit: str | None, test_file: str | None) -> Partition:
    if test_file:
        p = Path(test_file)
        return Partition(str(p), p.stat().st_size, None, is_file=True)
    if sys.platform != "darwin":
        raise Abort("This flasher drives macOS `diskutil`/`dd`. On other systems write the image yourself.")
    if explicit:
        m = re.fullmatch(r"(?:/dev/)?r?(disk\d+)(s\d+)", explicit)
        if not m:
            raise Abort(f"--partition must look like /dev/disk4s2, got {explicit!r}")
        node, whole = f"/dev/{m.group(1)}{m.group(2)}", f"/dev/{m.group(1)}"
    else:
        found = []
        for disk in _diskutil_plist("list", "-plist", "external", "physical").get("AllDisksAndPartitions", []):
            for part in disk.get("Partitions", []):
                if part.get("Content") == "Apple_MDFW":
                    found.append((f"/dev/{part['DeviceIdentifier']}", f"/dev/{disk['DeviceIdentifier']}"))
        if not found:
            raise Abort("No Mac-formatted iPod found (no external Apple_MDFW partition). Is it connected and "
                        "showing a disk? For a Windows-formatted iPod pass --partition.")
        if len(found) > 1:
            raise Abort("More than one iPod firmware partition found: "
                        + ", ".join(n for n, _ in found) + ". Pick one with --partition.")
        node, whole = found[0]
    info = _diskutil_plist("info", "-plist", node)
    size = int(info.get("Size") or info.get("TotalSize") or 0)
    if info.get("Internal") or not (MIN_PARTITION <= size <= MAX_PARTITION):
        raise Abort(f"{node} does not look like an iPod firmware partition "
                    f"(internal={info.get('Internal')}, size={size:,} B). Refusing to touch it.")
    return Partition(node, size, whole)


# --------------------------------------------------------------------------- helpers
def new_path(d: Path, stem: str) -> Path:
    d.mkdir(parents=True, exist_ok=True)
    ts = dt.datetime.now().strftime("%Y%m%d-%H%M%S")
    p = d / f"{stem}_{ts}.bin"
    n = 2
    while p.exists():
        p = d / f"{stem}_{ts}_{n}.bin"
        n += 1
    return p


def confirm(msg: str, yes: bool) -> None:
    if yes:
        return
    if input(msg + " Type YES to continue: ").strip() != "YES":
        raise Abort("Cancelled. Nothing was written to the iPod.")


def check_firmware_image(data: bytes, what: str) -> None:
    if len(data) < 0x200 or data[0x100:0x104] != HEADER_MAGIC:
        raise Abort(f"{what} does not start with an Apple iPod firmware header. Refusing to continue.")


def build(src: Path, out: Path, features: str | None) -> tuple[bool, str]:
    """Run the firmware build on a dump. Returns (ok, last line of output)."""
    env = dict(os.environ)
    tool_dirs = sorted(glob.glob(str(ROOT / ".toolchain" / "*" / "bin")))
    if tool_dirs:
        env["PATH"] = os.pathsep.join(tool_dirs + [env.get("PATH", "")])
    cmd = [sys.executable, str(BUILD_SCRIPT), "--input", str(src), "--output", str(out), "--skip-verify"]
    if features:
        cmd += ["--features", features]
    r = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, env=env, cwd=str(ROOT))
    lines = [ln for ln in r.stdout.decode(errors="replace").splitlines() if ln.strip()]
    last = lines[-1] if lines else "(no output)"
    return (r.returncode == 0 and out.is_file()), last


def load_stock_osos(ipsw: Path) -> bytes:
    """Apple's stock mini 2G 1.4.1 system image, taken from the user's own copy of Apple's IPSW."""
    if not ipsw.is_file():
        raise Abort(f"Apple's iPod_7.1.4.1.ipsw not found at {ipsw} (pass --ipsw).")
    try:
        with zipfile.ZipFile(ipsw) as zf:
            names = [n for n in zf.namelist() if Path(n).name.startswith("Firmware-")]
            if len(names) != 1:
                raise Abort(f"{ipsw.name} does not contain exactly one Firmware-* file.")
            fw = zf.read(names[0])
    except zipfile.BadZipFile:
        raise Abort(f"{ipsw} is not an .ipsw archive.")
    osos = fw[OSOS_FILE_OFFSET : OSOS_FILE_OFFSET + STOCK_OSOS_LEN]
    if sha(osos) != STOCK_OSOS_SHA256:
        raise Abort(f"{ipsw.name} is not Apple's iPod mini 2G 1.4.1 firmware (system image hash mismatch).")
    return osos


def stock_image_from(current: bytes, stock_osos: bytes) -> bytes:
    """Return `current` with its system image replaced by the stock one (same size only)."""
    magic, tag, _eid, dev, ln = struct.unpack_from("<4s4sIII", current, DIR_OFFSET)
    if magic != b"!ATA" or tag != b"soso" or dev != OSOS_DEV:
        raise Abort("Unexpected firmware directory: this is not an iPod mini 1.4.1 firmware partition.")
    if ln != STOCK_OSOS_LEN:
        raise Abort(f"The system image on this iPod is {ln:,} B, not the stock {STOCK_OSOS_LEN:,} B, so it was "
                    "repacked (for example by a build from this repo). Use --restore with a stock_*.bin or "
                    "a backup taken before it was flashed.")
    out = bytearray(current)
    out[OSOS_FILE_OFFSET : OSOS_FILE_OFFSET + STOCK_OSOS_LEN] = stock_osos
    struct.pack_into("<I", out, DIR_OFFSET + 28, sum(stock_osos) & 0xFFFFFFFF)
    return bytes(out)


# --------------------------------------------------------------------------- commands
def to_stock(a: argparse.Namespace) -> int:
    part = find_partition(a.partition, a.test_partition_file)
    bdir = Path(a.backup_dir).expanduser()
    stock_osos = load_stock_osos(Path(a.ipsw).expanduser())
    print(f"Firmware partition: {part.node} ({part.size:,} B)")

    print("1/4  Backing up the iPod firmware partition…")
    current = part.read()
    check_firmware_image(current, f"{part.node}")
    backup = next((p for p in sorted(bdir.glob("mdfw_backup_*.bin"))
                   if p.stat().st_size == len(current) and p.read_bytes() == current), None)
    if backup is None:
        backup = new_path(bdir, "mdfw_backup")
        backup.write_bytes(current)
    print(f"     Backup: {backup} (sha256 {sha(current)[:16]}…)")

    print("2/4  Putting Apple's stock 1.4.1 system image back…")
    image = stock_image_from(current, stock_osos)
    if image == current:
        print("\nThis iPod already runs Apple's stock 1.4.1 system image. Nothing to do.")
        return 0
    diff = sum(1 for x, y in zip(current, image) if x != y)
    out = new_path(bdir, "stock_mdfw")
    out.write_bytes(image)
    # The build only accepts genuine stock 1.4.1 containers, so use it as an independent check.
    probe = new_path(bdir, "probe")
    ok, last = build(out, probe, None)
    probe.unlink(missing_ok=True)
    if not ok:
        out.unlink(missing_ok=True)
        raise Abort(f"The rebuilt image is not recognised as stock 1.4.1: {last}\n"
                    f"Nothing was written. Your backup is at {backup}.")
    print(f"     {diff:,} bytes differ from what the iPod has now; the rest of the partition is unchanged.")
    print(f"     Image: {out} (sha256 {sha(image)[:16]}…), recognised as stock 1.4.1")

    if a.dry_run:
        print("\nDry run: stopping before the write. Nothing was written to the iPod.")
        return 0
    print("3/4  Ready to write.")
    print("     Keep the iPod connected and charged, and do not touch it until this finishes.")
    confirm(f"     This overwrites the firmware on {part.node}.", a.yes)
    part.unmount()
    part.write(image)
    print("4/4  Verifying by reading it back…")
    if part.read() == image:
        ejected = part.eject()
        print("\nSUCCESS: the iPod holds stock 1.4.1. "
              + ("It has been ejected and will restart; unplug it when you like."
                 if ejected else "Eject it, then disconnect and let it reboot."))
        print(f"The firmware it had before is kept at: {backup}")
        return 0
    print("\nWARNING: read-back does NOT match. Do not disconnect yet. Retry, or restore your backup:")
    print(f"  {sys.executable} {Path(sys.argv[0])} --restore {backup} --partition {part.node}")
    return 1


def flash(a: argparse.Namespace) -> int:
    part = find_partition(a.partition, a.test_partition_file)
    bdir = Path(a.backup_dir).expanduser()
    print(f"Firmware partition: {part.node} ({part.size:,} B)")

    print("1/5  Backing up the iPod firmware partition…")
    current = part.read()
    check_firmware_image(current, f"{part.node}")
    backup = next((p for p in sorted(bdir.glob("mdfw_backup_*.bin"))
                   if p.stat().st_size == len(current) and p.read_bytes() == current), None)
    if backup is None:
        backup = new_path(bdir, "mdfw_backup")
        backup.write_bytes(current)
    print(f"     Backup: {backup} (sha256 {sha(current)[:16]}…)")

    print("2/5  Building the firmware from your own dump…")
    features = a.features
    if a.add:
        if not features:
            # The build's default set, read from the build script without importing it.
            m = re.search(r"^DEFAULT_FEATURES = \(\n(.*?)^\)", BUILD_SCRIPT.read_text(), re.S | re.M)
            if not m:
                raise Abort("Could not read DEFAULT_FEATURES from the build script for --add.")
            features = "".join(re.findall(r'"([^"]*)"', m.group(1)))
        features = ",".join([features] + [f.strip() for f in a.add.split(",") if f.strip()])
        print(f"     Optional features added: {a.add}")
    out = new_path(bdir, "lite_mdfw")
    candidates = [Path(a.stock).expanduser()] if a.stock else [backup] + sorted(
        bdir.glob("stock_*.bin"), reverse=True) + sorted(
        (p for p in bdir.glob("mdfw_backup_*.bin") if p != backup), reverse=True)
    used, last = None, ""
    for cand in candidates:
        if cand.stat().st_size != part.size:
            continue
        ok, last = build(cand, out, features)
        if ok:
            used = cand
            break
        out.unlink(missing_ok=True)
        if cand == backup and not a.stock:
            print("     The iPod's current firmware is not stock 1.4.1; trying earlier backups as build input…")
    if used is None:
        raise Abort("Could not build from this iPod's firmware or any earlier backup.\n"
                    f"Last build message: {last}\n"
                    "The build needs stock Apple 1.4.1 for the iPod mini 2G (pass a stock dump with --stock).\n"
                    f"Nothing was written. Your backup is at {backup}.")
    patched = out.read_bytes()
    check_firmware_image(patched, "The built image")
    print(f"     {last}")
    print(f"     Built from: {used.name}")
    print(f"     Image: {out} (sha256 {sha(patched)[:16]}…)")
    if patched == current:
        out.unlink(missing_ok=True)
        print("\nThe iPod already holds exactly this build. Nothing to do.")
        return 0
    if len(patched) != part.size:
        raise Abort(f"Built image is {len(patched):,} B but the partition is {part.size:,} B. Nothing written.")

    if a.dry_run:
        print("\nDry run: stopping before the write. Nothing was written to the iPod.")
        return 0

    print("3/5  Ready to write.")
    print("     Keep the iPod connected and charged, and do not touch it until this finishes.")
    confirm(f"     This overwrites the firmware on {part.node}.", a.yes)
    print("4/5  Unmounting and writing…")
    part.unmount()
    part.write(patched)

    print("5/5  Verifying by reading it back…")
    if part.read() == patched:
        ejected = part.eject()
        print("\nSUCCESS: the iPod holds the new firmware. "
              + ("It has been ejected and will restart; unplug it when you like."
                 if ejected else "Eject it, then disconnect and let it reboot."))
        print(f"The firmware it had before is kept at: {backup}")
        return 0
    print("\nWARNING: read-back does NOT match. Do not disconnect yet. Retry, or restore your backup:")
    print(f"  {sys.executable} {Path(sys.argv[0])} --restore {backup} --partition {part.node}")
    return 1


def restore(a: argparse.Namespace) -> int:
    part = find_partition(a.partition, a.test_partition_file)
    src = Path(a.restore).expanduser()
    data = src.read_bytes()
    check_firmware_image(data, src.name)
    if len(data) != part.size:
        raise Abort(f"{src.name} is {len(data):,} B but {part.node} is {part.size:,} B. Not a backup of this layout.")
    print(f"Restoring {src} (sha256 {sha(data)[:16]}…) onto {part.node}")
    if a.dry_run:
        print("Dry run: nothing was written.")
        return 0
    confirm(f"     This overwrites the firmware on {part.node}.", a.yes)
    part.unmount()
    part.write(data)
    if part.read() != data:
        print("\nWARNING: read-back does NOT match. Do not disconnect; run the restore again.")
        return 1
    ejected = part.eject()
    print("Restore written and verified. "
          + ("The iPod has been ejected and will restart." if ejected else "Eject and reboot the iPod."))
    return 0


def main() -> int:
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--partition", help="firmware partition, e.g. /dev/disk4s2 (auto-detected for Mac-formatted iPods)")
    p.add_argument("--backup-dir", default=str(DEFAULT_BACKUP_DIR), help="where backups and built images are kept")
    p.add_argument("--stock", metavar="DUMP.bin", help="build from this stock firmware dump instead of the iPod's current one")
    p.add_argument("--features", help="feature list passed to the build (default: the build's default set)")
    p.add_argument("--add", metavar="FEATURES",
                   help="optional features to add to the default set, e.g. --add jack_resume (Settings -> Jack Mode)")
    p.add_argument("--dry-run", action="store_true", help="back up and build, but do not write")
    p.add_argument("--yes", action="store_true", help="skip the confirmation prompt")
    p.add_argument("--restore", metavar="BACKUP.bin", help="write a backup back to the iPod")
    p.add_argument("--to-stock", action="store_true", help="put Apple's stock 1.4.1 system image back")
    p.add_argument("--ipsw", default=str(DEFAULT_IPSW), help="Apple's iPod_7.1.4.1.ipsw (for --to-stock)")
    p.add_argument("--test-partition-file", help=argparse.SUPPRESS)  # tests: use a file instead of a disk
    a = p.parse_args()
    try:
        if a.to_stock:
            return to_stock(a)
        return restore(a) if a.restore else flash(a)
    except (Abort, OSError) as exc:
        print(f"\nStopped: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
