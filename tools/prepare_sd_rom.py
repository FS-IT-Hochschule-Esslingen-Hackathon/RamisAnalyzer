#!/usr/bin/env python3
"""Converts ROM/{banner.png, boot.wav, jubel.wav} for ESP32-S3 SD playback (/rom/)."""

import argparse
from pathlib import Path
import struct
import subprocess
import sys
import wave
from PIL import Image


REPO_ROOT = Path(__file__).resolve().parent.parent
ROM_DIR = REPO_ROOT / "ROM"
DEFAULT_OUT = ROM_DIR / "sd_ready"
TFT_W = 160
TFT_H = 128


def convert_banner(src_png: Path, dst_rgb: Path) -> None:
    img = Image.open(src_png).convert("RGB")
    # Fit inside 160x128 preserving aspect ratio on black background
    img.thumbnail((TFT_W, TFT_H), Image.Resampling.LANCZOS)
    canvas = Image.new("RGB", (TFT_W, TFT_H), (0, 0, 0))
    ox = (TFT_W - img.width) // 2
    oy = (TFT_H - img.height) // 2
    canvas.paste(img, (ox, oy))

    buf = bytearray(TFT_W * TFT_H * 2)
    idx = 0
    for r, g, b in canvas.getdata():
        rgb565 = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)
        struct.pack_into("<H", buf, idx, rgb565)
        idx += 2

    dst_rgb.parent.mkdir(parents=True, exist_ok=True)
    dst_rgb.write_bytes(buf)
    print(f"  [BANNER] {src_png.name} -> {dst_rgb} ({len(buf)} bytes, {TFT_W}x{TFT_H} RGB565)")


def convert_wav(src_wav: Path, dst_wav: Path) -> None:
    dst_wav.parent.mkdir(parents=True, exist_ok=True)
    tmp_wav = dst_wav.with_suffix(".tmp.wav")
    subprocess.run(
        [
            "ffmpeg",
            "-y",
            "-loglevel",
            "error",
            "-i",
            str(src_wav),
            "-ac",
            "1",
            "-ar",
            "16000",
            "-c:a",
            "pcm_s16le",
            str(tmp_wav),
        ],
        check=True,
    )

    with wave.open(str(tmp_wav), "rb") as w:
        raw = w.readframes(w.getnframes())
    tmp_wav.unlink(missing_ok=True)

    samples = list(struct.unpack(f"<{len(raw) // 2}h", raw))
    peak = max((abs(x) for x in samples), default=1) or 1
    target_peak = int(32767 * 0.891)  # -1 dBFS
    scale = target_peak / float(peak)
    norm = [max(-32768, min(32767, int(round(x * scale)))) for x in samples]

    with wave.open(str(dst_wav), "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(16000)
        w.writeframes(struct.pack(f"<{len(norm)}h", *norm))

    dur_s = len(norm) / 16000.0
    print(f"  [WAV]    {src_wav.name} -> {dst_wav} ({dst_wav.stat().st_size} bytes, {dur_s:.2f}s, 16kHz Mono)")


def main() -> int:
    parser = argparse.ArgumentParser(description="Convert ROM assets for ESP32-S3 microSD /rom/")
    parser.add_argument("--out", type=Path, default=DEFAULT_OUT)
    args = parser.parse_args()

    convert_banner(ROM_DIR / "banner.png", args.out / "banner.rgb")
    convert_wav(ROM_DIR / "boot.wav", args.out / "boot.wav")
    convert_wav(ROM_DIR / "jubel.wav", args.out / "jubel.wav")
    return 0


if __name__ == "__main__":
    sys.exit(main())
