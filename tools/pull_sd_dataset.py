#!/usr/bin/env python3
"""Pulls all .wav dataset clips from the XIAO ESP32-S3 microSD over USB-Serial."""

import argparse
from pathlib import Path
import sys
import time
import serial


DEFAULT_PORT = "/dev/ttyACM0"
DEFAULT_BAUD = 115200
REPO_ROOT = Path(__file__).resolve().parent.parent
DEFAULT_OUT_DIR = REPO_ROOT / "dataset"


def read_line_matching(ser: serial.Serial, prefixes: tuple[str, ...], timeout_s: float = 5.0) -> str:
    deadline = time.time() + timeout_s
    while time.time() < deadline:
        raw = ser.readline()
        if not raw:
            continue
        line = raw.decode("utf-8", errors="replace").strip()
        if any(line.startswith(p) for p in prefixes):
            return line
    raise TimeoutError(f"Timeout waiting for one of {prefixes}")


def list_sd_files(ser: serial.Serial) -> list[tuple[str, int]]:
    ser.reset_input_buffer()
    ser.write(b"L\n")
    ser.flush()

    files: list[tuple[str, int]] = []
    deadline = time.time() + 10.0
    while time.time() < deadline:
        raw = ser.readline()
        if not raw:
            continue
        line = raw.decode("utf-8", errors="replace").strip()
        if line == "END_LIST":
            return files
        if line.startswith("FILE "):
            parts = line.split()
            if len(parts) == 3:
                files.append((parts[1], int(parts[2])))
    raise TimeoutError("Timeout waiting for END_LIST")


def download_file(ser: serial.Serial, remote_path: str, expected_size: int) -> bytes:
    ser.reset_input_buffer()
    ser.write(f"G {remote_path}\n".encode("utf-8"))
    ser.flush()

    hdr = read_line_matching(ser, ("BEGIN ", "ERR_OPEN"), timeout_s=5.0)
    if hdr == "ERR_OPEN":
        raise RuntimeError(f"ESP32 could not open {remote_path}")

    size = int(hdr.split()[1])
    if size != expected_size:
        raise RuntimeError(f"Size mismatch for {remote_path}: expected {expected_size}, got {size}")

    data = bytearray()
    deadline = time.time() + max(10.0, size / 4000.0)
    while len(data) < size and time.time() < deadline:
        chunk = ser.read(size - len(data))
        if chunk:
            data.extend(chunk)

    if len(data) != size:
        raise RuntimeError(f"Incomplete read for {remote_path}: {len(data)}/{size} bytes")

    end_marker = read_line_matching(ser, ("END_FILE",), timeout_s=5.0)
    if end_marker != "END_FILE":
        raise RuntimeError(f"Missing END_FILE for {remote_path}")

    if data[:4] != b"RIFF" or data[8:12] != b"WAVE":
        raise RuntimeError(f"Invalid WAV header in {remote_path}")

    return bytes(data)


def delete_sd_file(ser: serial.Serial, remote_path: str) -> None:
    ser.reset_input_buffer()
    ser.write(f"X {remote_path}\n".encode("utf-8"))
    ser.flush()
    resp = read_line_matching(ser, ("DELETED ", "DELETE_FAIL "), timeout_s=5.0)
    if not resp.startswith("DELETED "):
        raise RuntimeError(f"Failed to delete {remote_path}: {resp}")


def main() -> int:
    parser = argparse.ArgumentParser(description="Copy .wav files from ESP32 microSD to repo dataset/")
    parser.add_argument("--port", default=DEFAULT_PORT)
    parser.add_argument("--baud", type=int, default=DEFAULT_BAUD)
    parser.add_argument("--out", type=Path, default=DEFAULT_OUT_DIR)
    parser.add_argument("--delete", action="store_true", help="Delete files from SD after verified copy")
    args = parser.parse_args()

    ser = serial.Serial(args.port, args.baud, timeout=0.5)
    ser.dtr = False
    ser.rts = False
    time.sleep(0.3)

    try:
        files = list_sd_files(ser)
        print(f"Found {len(files)} WAV file(s) on microSD.")
        if not files:
            return 0

        copied: list[tuple[Path, int]] = []
        deleted: list[str] = []

        for remote_path, size in files:
            rel = remote_path.lstrip("/")
            if rel.startswith("dataset/"):
                rel = rel[len("dataset/"):]
            local_path = args.out / rel
            local_path.parent.mkdir(parents=True, exist_ok=True)

            data = download_file(ser, remote_path, size)
            local_path.write_bytes(data)

            if not local_path.exists() or local_path.stat().st_size != size:
                raise RuntimeError(f"Local verification failed for {local_path}")

            copied.append((local_path, size))
            print(f"  [COPIED] {remote_path} -> {local_path} ({size} bytes)")

            if args.delete:
                delete_sd_file(ser, remote_path)
                deleted.append(remote_path)
                print(f"  [DELETED] {remote_path}")

        remaining = list_sd_files(ser)
        print(f"\nSummary: copied={len(copied)}, deleted={len(deleted)}, remaining_on_sd={len(remaining)}")
        return 0 if (not args.delete or len(remaining) == 0) else 1
    finally:
        ser.close()


if __name__ == "__main__":
    sys.exit(main())
