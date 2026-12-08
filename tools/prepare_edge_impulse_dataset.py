#!/usr/bin/env python3
"""Filters, crops (1.20s), and creates a balanced 2-class (goal vs no_goal) 80/20 Edge Impulse dataset."""

import math
from pathlib import Path
import shutil
import struct
import sys
import wave


REPO_ROOT = Path(__file__).resolve().parent.parent
DATASET_DIR = REPO_ROOT / "dataset"
OUT_DIR = REPO_ROOT / "dataset_ei_ready"
SOURCE_CLASSES = ("goal", "no_goal")
NO_GOAL_SUBTYPES = ("post_hit", "play_noise", "silence", "no_goal")

SAMPLE_RATE = 16000
CROP_SAMPLES = 19200     # 1.20 s -> 3 clean 1.00 s windows at stride 100 ms
PRE_PEAK_SAMPLES = 4800  # 0.30 s before impact peak
MIN_EVENT_PEAK = 1000    # filters empty false-triggers in goal / post_hit
MIN_PLAY_RMS = 0.0028    # filters near-silent play_noise clips

# Cap per channel (t1, t2) for balanced no_goal composition (chronological order kept)
MAX_PER_CH = {
    "goal": None,        # all valid
    "no_goal": None,     # all valid (new direct no_goal recordings)
    "post_hit": None,    # all valid
    "play_noise": None,  # all valid
    "silence": 8,        # 8 t1 + 8 t2 = 16
}
SESSION_GAP_SEC = 120.0


def read_wav_samples(path: Path) -> tuple[bool, list[int], str]:
    with wave.open(str(path), "rb") as w:
        ch = w.getnchannels()
        sw = w.getsampwidth()
        sr = w.getframerate()
        nframes = w.getnframes()
        raw = w.readframes(nframes)

    if ch != 1 or sw != 2 or sr != SAMPLE_RATE or nframes < CROP_SAMPLES:
        return False, [], f"bad format ch={ch} sw={sw} sr={sr} frames={nframes}"

    samples = list(struct.unpack(f"<{nframes}h", raw))
    return True, samples, ""


def write_wav_samples(path: Path, samples: list[int]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    raw = struct.pack(f"<{len(samples)}h", *samples)
    with wave.open(str(path), "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(SAMPLE_RATE)
        w.writeframes(raw)


def rms_of(samples: list[int]) -> float:
    if not samples:
        return 0.0
    return math.sqrt(sum((x / 32768.0) ** 2 for x in samples) / len(samples))


def subtype_of(src_cls: str, filename: str) -> str:
    if src_cls == "goal":
        return "goal"
    lower = filename.lower()
    if lower.startswith("post_hit_"):
        return "post_hit"
    if lower.startswith("play_noise_"):
        return "play_noise"
    if lower.startswith("silence_"):
        return "silence"
    return "no_goal"


def crop_for_class(subtype: str, samples: list[int]) -> tuple[list[int] | None, str]:
    n = len(samples)
    if subtype in ("goal", "post_hit"):
        peak_idx = max(range(n), key=lambda i: abs(samples[i]))
        peak_val = abs(samples[peak_idx])
        if peak_val < MIN_EVENT_PEAK:
            return None, f"empty/too quiet (peak={peak_val})"
        start = max(0, min(n - CROP_SAMPLES, peak_idx - PRE_PEAK_SAMPLES))
        return samples[start : start + CROP_SAMPLES], ""

    if subtype == "play_noise":
        best_start = 0
        best_rms = -1.0
        for start in range(0, n - CROP_SAMPLES + 1, 800):
            r = rms_of(samples[start : start + CROP_SAMPLES])
            if r > best_rms:
                best_rms = r
                best_start = start
        if best_rms < MIN_PLAY_RMS:
            return None, f"near-silent (best_rms={best_rms:.4f})"
        return samples[best_start : best_start + CROP_SAMPLES], ""

    if subtype == "no_goal":
        peak_idx = max(range(n), key=lambda i: abs(samples[i]))
        if abs(samples[peak_idx]) >= MIN_EVENT_PEAK:
            start = max(0, min(n - CROP_SAMPLES, peak_idx - PRE_PEAK_SAMPLES))
            return samples[start : start + CROP_SAMPLES], ""
        best_start = 0
        best_rms = -1.0
        for start in range(0, n - CROP_SAMPLES + 1, 800):
            r = rms_of(samples[start : start + CROP_SAMPLES])
            if r > best_rms:
                best_rms = r
                best_start = start
        return samples[best_start : best_start + CROP_SAMPLES], ""

    start = (n - CROP_SAMPLES) // 2
    return samples[start : start + CROP_SAMPLES], ""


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

    ei_counts = {
        "goal": {"train": 0, "test": 0, "t1": 0, "t2": 0},
        "no_goal": {"train": 0, "test": 0, "t1": 0, "t2": 0},
    }

    buckets: dict[str, dict[str, list[tuple[Path, list[int]]]]] = {
        k: {"t1": [], "t2": [], "other": []}
        for k in ("goal", *NO_GOAL_SUBTYPES)
    }

    for src_cls in SOURCE_CLASSES:
        cls_dir = DATASET_DIR / src_cls
        files = sorted(cls_dir.glob("*.wav")) if cls_dir.exists() else []
        for f in files:
            ok, samples, _ = read_wav_samples(f)
            if not ok:
                continue
            sub = subtype_of(src_cls, f.name)
            cropped, _ = crop_for_class(sub, samples)
            if cropped is None:
                continue
            buckets[sub][channel_of(f.name)].append((f, cropped))

    print(f"{'Source':<11} -> {'EI_Label':<8} | {'T1':>2} | {'T2':>2} | {'Used':>4} | {'Train':>5} | {'Test':>4} | {'AvgRMS':>7}")
    print("-" * 68)

    for sub in ("goal", *NO_GOAL_SUBTYPES):
        ei_label = "goal" if sub == "goal" else "no_goal"
        kept_by_ch = buckets[sub]
        if not any(kept_by_ch.values()):
            continue

        cap = MAX_PER_CH[sub]
        rms_vals: list[float] = []
        cls_train = 0
        cls_test = 0
        used_t1 = 0
        used_t2 = 0

        for ch_key in ("t1", "t2", "other"):
            items = sorted(
                kept_by_ch[ch_key],
                key=lambda item: (item[0].stat().st_mtime, item[0].name),
            )
            if cap is not None:
                items = items[:cap]
            if not items:
                continue
            if ch_key == "t1":
                used_t1 += len(items)
            elif ch_key == "t2":
                used_t2 += len(items)

            sessions: list[list[tuple[Path, list[int]]]] = []
            for item in items:
                mtime = item[0].stat().st_mtime
                if not sessions or (mtime - sessions[-1][-1][0].stat().st_mtime) > SESSION_GAP_SEC:
                    sessions.append([item])
                else:
                    sessions[-1].append(item)

            for sess in sessions:
                n_train = int(len(sess) * 0.8)
                if len(sess) >= 2 and n_train == len(sess):
                    n_train = len(sess) - 1
                if len(sess) == 1:
                    n_train = 1

                for src, cropped in sess[:n_train]:
                    write_wav_samples(OUT_DIR / "training" / f"{ei_label}.{src.name}", cropped)
                    rms_vals.append(rms_of(cropped))
                    cls_train += 1

                for src, cropped in sess[n_train:]:
                    write_wav_samples(OUT_DIR / "testing" / f"{ei_label}.{src.name}", cropped)
                    rms_vals.append(rms_of(cropped))
                    cls_test += 1

        ei_counts[ei_label]["train"] += cls_train
        ei_counts[ei_label]["test"] += cls_test
        ei_counts[ei_label]["t1"] += used_t1
        ei_counts[ei_label]["t2"] += used_t2
        avg_rms = (sum(rms_vals) / len(rms_vals)) if rms_vals else 0.0

        print(
            f"{sub:<11} -> {ei_label:<8} | {used_t1:>2} | {used_t2:>2} | "
            f"{len(rms_vals):>4} | {cls_train:>5} | {cls_test:>4} | {avg_rms:>7.4f}"
        )

    print("-" * 68)
    for lbl in ("goal", "no_goal"):
        c = ei_counts[lbl]
        tot = c["train"] + c["test"]
        print(
            f"EI [{lbl:<7}] total={tot:>3} (T1={c['t1']}, T2={c['t2']}) -> "
            f"Train={c['train']} ({c['train']*3} win), Test={c['test']} ({c['test']*3} win)"
        )
    print(f"\nEdge Impulse 2-class upload folders ready: {OUT_DIR}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
