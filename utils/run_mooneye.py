#!/usr/bin/env python3
"""Download and run the Mooneye Game Boy test suite against lameboy.

The test ROMs report pass/fail over the serial port: passing tests send the
Fibonacci bytes 03 05 08 0d 15 22 and failing tests send 42 six times.

Usage:
    python3 utils/run_mooneye.py --lameboy build/lameboy
    python3 utils/run_mooneye.py --suite acceptance --filter ppu
"""

from __future__ import annotations

import argparse
import pathlib
import shutil
import subprocess
import sys
import urllib.request
import zipfile

MOONEYE_VERSION = "mts-20260714-0944-31510e1"
MOONEYE_URL = (
    "https://gekkio.fi/files/mooneye-test-suite/"
    f"{MOONEYE_VERSION}/{MOONEYE_VERSION}.zip"
)
PASS_SIGNATURE = b"\x03\x05\x08\r\x15\""
FAIL_SIGNATURE = b"BBBBBB"

# Suffixes for console models other than the generic DMG this emulator targets.
# G = DMG + MGB, S = SGB + SGB2, GS = all DMG/MGB/SGB variants.
UNSUPPORTED_SUFFIXES = {"dmg0", "mgb", "sgb", "sgb2", "S", "cgb", "agb", "ags"}


def is_dmg_applicable(relative_rom: pathlib.Path) -> bool:
    if relative_rom.parts[0] != "acceptance":
        return True
    stem = relative_rom.stem
    if "-" not in stem:
        return True
    suffix = stem.rsplit("-", 1)[1]
    if suffix in UNSUPPORTED_SUFFIXES:
        return False
    if suffix.startswith(("cgb", "agb", "ags")):
        return False
    return True


def ensure_suite(cache_dir: pathlib.Path) -> pathlib.Path:
    suite_root = cache_dir / MOONEYE_VERSION
    if suite_root.is_dir():
        return suite_root
    cache_dir.mkdir(parents=True, exist_ok=True)
    zip_path = cache_dir / f"{MOONEYE_VERSION}.zip"
    if not zip_path.is_file() or zip_path.stat().st_size == 0:
        print(f"Downloading Mooneye test suite from {MOONEYE_URL}")
        with urllib.request.urlopen(MOONEYE_URL, timeout=120) as response:
            with zip_path.open("wb") as output:
                shutil.copyfileobj(response, output)
    with zipfile.ZipFile(zip_path) as archive:
        archive.extractall(cache_dir)
    if not suite_root.is_dir():
        raise RuntimeError(f"Mooneye archive did not contain {MOONEYE_VERSION}/")
    return suite_root


def collect_roms(suite_root: pathlib.Path, suites: list[str], filter_text: str | None):
    roms: list[pathlib.Path] = []
    for suite in suites:
        suite_dir = suite_root / suite
        if not suite_dir.is_dir():
            continue
        roms.extend(sorted(suite_dir.rglob("*.gb")))
    result = []
    for rom in roms:
        relative = rom.relative_to(suite_root)
        if not is_dmg_applicable(relative):
            continue
        if filter_text and filter_text not in str(relative):
            continue
        result.append(rom)
    return result


def load_known_failures(path: pathlib.Path | None) -> set[str]:
    if path is None or not path.is_file():
        return set()
    known: set[str] = set()
    for line in path.read_text(encoding="utf-8").splitlines():
        stripped = line.strip()
        if stripped and not stripped.startswith("#"):
            known.add(stripped)
    return known


def run_rom(lameboy: pathlib.Path, rom: pathlib.Path, frames: int, timeout: float):
    try:
        completed = subprocess.run(
            [str(lameboy), str(rom), "--frames", str(frames), "--serial"],
            capture_output=True,
            timeout=timeout,
        )
    except subprocess.TimeoutExpired:
        return "timeout"
    output = completed.stdout + completed.stderr
    if PASS_SIGNATURE in output:
        return "pass"
    if FAIL_SIGNATURE in output:
        return "fail"
    return "no-result"


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--lameboy", type=pathlib.Path, default=pathlib.Path("build/lameboy"))
    parser.add_argument("--cache-dir", type=pathlib.Path, default=pathlib.Path("build/mooneye"))
    parser.add_argument(
        "--suite",
        choices=("acceptance", "emulator-only", "all"),
        default="all",
        help="Which suite directories to run (default: all = acceptance + emulator-only)",
    )
    parser.add_argument("--filter", default=None, help="Only run ROM paths containing this text")
    parser.add_argument("--frames", type=int, default=240, help="Frames to emulate per ROM")
    parser.add_argument("--timeout", type=float, default=15.0, help="Wall timeout per ROM")
    parser.add_argument(
        "--known-failures",
        type=pathlib.Path,
        default=pathlib.Path("utils/mooneye_known_failures.txt"),
        help="File listing known failing ROM paths (relative to suite root)",
    )
    parser.add_argument(
        "--strict",
        action="store_true",
        help="Ignore the known-failures file and fail on every failing test",
    )
    args = parser.parse_args()

    if not args.lameboy.is_file():
        print(f"error: lameboy binary not found at {args.lameboy}", file=sys.stderr)
        return 2

    suite_root = ensure_suite(args.cache_dir)
    suites = ["acceptance", "emulator-only"] if args.suite == "all" else [args.suite]
    roms = collect_roms(suite_root, suites, args.filter)
    if not roms:
        print("error: no matching Mooneye ROMs found", file=sys.stderr)
        return 2

    known = set() if args.strict else load_known_failures(args.known_failures)
    passed = 0
    known_failures = 0
    unexpected_failures: list[str] = []
    unexpected_passes: list[str] = []
    seen_known: set[str] = set()

    for rom in roms:
        relative = str(rom.relative_to(suite_root))
        result = run_rom(args.lameboy.resolve(), rom, args.frames, args.timeout)
        is_known = relative in known
        if result == "pass":
            passed += 1
            if is_known:
                unexpected_passes.append(relative)
            print(f"PASS {relative}")
        else:
            label = "FAIL" if result == "fail" else result.upper()
            if is_known:
                known_failures += 1
                seen_known.add(relative)
                print(f"KNOWN-{label} {relative}")
            else:
                unexpected_failures.append(relative)
                print(f"{label} {relative}")

    if unexpected_passes:
        print("\nPreviously known failures that now pass; remove them from the list:")
        for relative in unexpected_passes:
            print(f"  {relative}")

    print(
        f"\nMooneye summary: {passed} passed, {known_failures} known failures, "
        f"{len(unexpected_failures)} unexpected failures, "
        f"{len(roms)} ROMs"
    )
    if unexpected_failures:
        print("Failing ROMs:")
        for relative in unexpected_failures:
            print(f"  {relative}")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
