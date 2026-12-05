#!/usr/bin/env python3
"""Validates dataset/*.wav clips and creates an 80/20 session-based Edge Impulse upload tree."""

import math
from pathlib import Path
import shutil
import struct
import sys
import wave


REPO_ROOT = Path(__file__).resolve().parent.parent
DATASET_DIR = REPO_ROOT / "dataset"
OUT_DIR = REPO_ROOT / "dataset_ei_ready"
CLASSES = ("goal", "post_hit", "play_noise", "silence")


def analyze_wav(path: Path) -> dict:
    with wave.open(str(path), "rb") as w:
        ch = w.getnchannels()
        sw = w.getsampwidth()
        sr = w.getframerate()
        nframes = w.getnframes()
        raw = w.readframes(nframes)

    dur = nframes / float(sr) if sr else 0.0
    if sw != 2 or ch != 1 or sr != 16000 or len(raw) < 2:
        return {
            "valid": False,
            "reason": f"bad format ch={ch} sw={sw} sr={sr} frames={nframes}",
            "dur": dur,
            "peak": 0,
            "rms": 0.0,
            "clipped": 0,
        }

    samples = struct.unpack(f"<{len(raw) // 2}h", raw)
    peak = max(abs(x) for x in samples)
    rms = math.sqrt(sum((x / 32768.0) ** 2 for x in samples) / len(samples))
    clipped = sum(1 for x in samples if abs(x) >= 32760)
    return {
        "valid": True,
        "dur": dur,
        "peak": peak,
        "rms": rms,
        "clipped": clipped,
    }


def channel_of(name: str) -> str:
    lower = name.lower()
    if "_t1_" in lower:
        return "t1"
    if "_t2_" in lower:
        return "t2"
    return "other"


def main() -> int:
    if not DATASET_DIR.exists():
        print(f"ERROR: {DATASET_DIR} does not exist.")
        return 1

    if OUT_DIR.exists():
        shutil.rmtree(OUT_DIR)

    flagged: list[tuple[str, str, dict]] = []
    total_train = 0
    total_test = 0
    total_all = 0

    print(
        f"{'Class':<12} | {'T1':>3} | {'T2':>3} | {'Total':>5} | {'Train':>5} | {'Test':>4} | {'AvgRMS':>7}"
    )
    print("-" * 58)

    for cls in CLASSES:
        cls_dir = DATASET_DIR / cls
        files = sorted(cls_dir.glob("*.wav")) if cls_dir.exists() else []
        by_ch: dict[str, list[Path]] = {"t1": [], "t2": [], "other": []}
        rms_vals: list[float] = []

        for f in files:
            info = analyze_wav(f)
            if not info["valid"]:
                flagged.append((cls, f.name, {"flag": info["reason"], **info}))
                continue
            if info["dur"] < 1.0:
                flagged.append((cls, f.name, {"flag": f"SHORT ({info['dur']:.2f}s)", **info}))
            elif info["clipped"] > 50:
                flagged.append((cls, f.name, {"flag": f"CLIPPED ({info['clipped']} samples)", **info}))
            elif cls in ("goal", "post_hit") and info["rms"] < 0.005:
                flagged.append((cls, f.name, {"flag": f"QUIET (rms={info['rms']:.4f})", **info}))

            rms_vals.append(info["rms"])
            by_ch[channel_of(f.name)].append(f)

        cls_train = 0
        cls_test = 0
        for ch_key in ("t1", "t2", "other"):
            ch_files = by_ch[ch_key]
            if not ch_files:
                continue
            n_train = int(len(ch_files) * 0.8)
            if len(ch_files) >= 2 and n_train == len(ch_files):
                n_train = len(ch_files) - 1
            if len(ch_files) == 1:
                n_train = 1

            train_files = ch_files[:n_train]
            test_files = ch_files[n_train:]

            for src in train_files:
                dst = OUT_DIR / "training" / f"{cls}.{src.name}"
                dst.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(src, dst)
                cls_train += 1

            for src in test_files:
                dst = OUT_DIR / "testing" / f"{cls}.{src.name}"
                dst.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(src, dst)
                cls_test += 1

        avg_rms = (sum(rms_vals) / len(rms_vals)) if rms_vals else 0.0
        n_valid = len(rms_vals)
        total_all += n_valid
        total_train += cls_train
        total_test += cls_test

        print(
            f"{cls:<12} | {len(by_ch['t1']):>3} | {len(by_ch['t2']):>3} | "
            f"{n_valid:>5} | {cls_train:>5} | {cls_test:>4} | {avg_rms:>7.4f}"
        )

    print("-" * 58)
    print(f"{'TOTAL':<12} | {'':>3} | {'':>3} | {total_all:>5} | {total_train:>5} | {total_test:>4} |")
    print(f"\nEdge Impulse upload directory ready: {OUT_DIR}")

    if flagged:
        print(f"\nFlagged clips ({len(flagged)}):")
        for cls, fname, info in flagged:
            print(
                f"  - {cls}/{fname}: {info['flag']} "
                f"(peak={info['peak']}, rms={info['rms']:.4f}, clipped={info['clipped']})"
            )
    else:
        print("\nFlagged clips: 0 (alle Clips sauber!)")

    return 0


if __name__ == "__main__":
    sys.exit(main())
