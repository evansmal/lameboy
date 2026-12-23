#!/usr/bin/env python3
"""Download and run external Game Boy conformance test ROMs against lameboy."""

from __future__ import annotations

import argparse
import os
import subprocess
import sys
import urllib.error
import urllib.parse
import urllib.request
from pathlib import Path

BLARGG_CPU_URL = (
    "https://github.com/retrio/gb-test-roms/raw/master/cpu_instrs/individual/"
)
BLARGG_CPU_ROMS = (
    "01-special.gb",
    "02-interrupts.gb",
    "03-op sp,hl.gb",
    "04-op r,imm.gb",
    "05-op rp.gb",
    "06-ld r,r.gb",
    "07-jr,jp,call,ret,rst.gb",
    "08-misc instrs.gb",
    "09-op r,r.gb",
    "10-bit ops.gb",
    "11-op a,(hl).gb",
)
SUITES = {
    "blargg-cpu": (BLARGG_CPU_URL, BLARGG_CPU_ROMS),
}
RUN_FRAMES = "1500"
DOWNLOAD_TIMEOUT_SECONDS = 120
RUN_TIMEOUT_SECONDS = 180


def parse_args(argv: list[str]) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--lameboy",
        default="build/lameboy",
        help="path to the lameboy executable (default: build/lameboy)",
    )
    parser.add_argument(
        "--cache-dir",
        default="build/test-roms",
        help="directory for downloaded ROMs (default: build/test-roms)",
    )
    parser.add_argument(
        "--suite",
        default="blargg-cpu",
        choices=sorted(SUITES),
        help="test suite to run (default: blargg-cpu)",
    )
    parser.add_argument(
        "--filter",
        default=None,
        help="only run ROMs whose names contain this substring",
    )
    return parser.parse_args(argv)


def download_rom(url: str, destination: Path) -> None:
    if destination.is_file() and destination.stat().st_size > 0:
        return

    destination.parent.mkdir(parents=True, exist_ok=True)
    request = urllib.request.Request(
        url, headers={"User-Agent": "lameboy-conformance/1.0"}
    )
    partial_path = destination.with_name(destination.name + ".part")
    try:
        with urllib.request.urlopen(request, timeout=DOWNLOAD_TIMEOUT_SECONDS) as response:
            content = response.read()
        if not content:
            raise RuntimeError("downloaded file is empty")
        partial_path.write_bytes(content)
        partial_path.replace(destination)
    except (OSError, urllib.error.URLError, RuntimeError) as error:
        partial_path.unlink(missing_ok=True)
        raise RuntimeError(f"failed to download {url}: {error}") from error


def run_rom(lameboy: Path, rom_path: Path) -> tuple[bool, str, int]:
    command = [
        str(lameboy),
        str(rom_path),
        "--frames",
        RUN_FRAMES,
        "--serial",
    ]
    try:
        result = subprocess.run(
            command,
            capture_output=True,
            text=True,
            errors="replace",
            timeout=RUN_TIMEOUT_SECONDS,
            check=False,
        )
    except subprocess.TimeoutExpired as error:
        output = ""
        if error.stdout:
            output += error.stdout if isinstance(error.stdout, str) else error.stdout.decode(
                errors="replace"
            )
        if error.stderr:
            output += error.stderr if isinstance(error.stderr, str) else error.stderr.decode(
                errors="replace"
            )
        return False, output + f"\nTimed out after {RUN_TIMEOUT_SECONDS}s", -1
    except OSError as error:
        return False, f"failed to execute {lameboy}: {error}", -1

    output = result.stdout
    if result.stderr:
        output += "\n" + result.stderr
    return "Passed" in output, output, result.returncode


def main(argv: list[str] | None = None) -> int:
    args = parse_args(sys.argv[1:] if argv is None else argv)

    lameboy = Path(args.lameboy)
    if not lameboy.is_file():
        print(f"error: lameboy executable not found at {lameboy}", file=sys.stderr)
        return 1
    if not os.access(lameboy, os.X_OK):
        print(f"error: {lameboy} is not executable", file=sys.stderr)
        return 1

    base_url, rom_names = SUITES[args.suite]
    if args.filter is not None:
        rom_names = tuple(name for name in rom_names if args.filter in name)
        if not rom_names:
            print(f"error: no ROMs in suite {args.suite} match {args.filter!r}", file=sys.stderr)
            return 1

    cache_dir = Path(args.cache_dir)
    downloaded = 0
    download_failures = 0
    passed = 0
    failed = 0

    print(f"Running suite {args.suite} ({len(rom_names)} ROMs) with {lameboy}")
    for name in rom_names:
        rom_path = cache_dir / name
        was_cached = rom_path.is_file() and rom_path.stat().st_size > 0
        url = base_url + urllib.parse.quote(name)
        try:
            download_rom(url, rom_path)
        except RuntimeError as error:
            print(f"[FAIL] {name}: {error}")
            download_failures += 1
            continue
        if not was_cached:
            downloaded += 1

        ok, output, returncode = run_rom(lameboy, rom_path)
        if ok:
            print(f"[PASS] {name}")
            passed += 1
        else:
            print(f"[FAIL] {name} (exit code {returncode}, missing 'Passed' output)")
            if output.strip():
                for line in output.rstrip().splitlines():
                    print(f"    {line}")
            failed += 1

    total = len(rom_names)
    print(
        f"Summary: {passed}/{total} passed, {failed} failed, "
        f"{download_failures} download error(s), {downloaded} downloaded"
    )
    if failed != 0 or download_failures != 0:
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
