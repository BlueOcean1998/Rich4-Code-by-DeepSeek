#!/usr/bin/env python3
"""Pre-decode the original Rich4 movies (endings and opening flights) for the rebuilt engine.

The original Media/*.AVI files use Indeo Video 5 (IV50), which Windows 10/11
does not ship a decoder for.  The rebuild therefore stores the frames as
MJPEG inside a very small container (assets/video/*.r4v) and the soundtrack
as PCM WAV.  The game decodes the JPEG frames with Windows Imaging Component
(WIC), which is part of Windows 10/11, and plays the WAV with WinMM.

Container format (little endian):
    8  bytes  magic "R4CUTV1\\0"
    u32       width
    u32       height
    u32       frame count
    u32       fps * 1000
    u32       duration in milliseconds (max of video and audio)
    u32       reserved
    u32[]     JPEG byte size of each frame
    ...       concatenated JPEG frames

Usage (run from the repository root with a Python that has no third-party
requirements; Pillow is not needed):
    python tools/extract_cutscenes.py --media-dir "<original>/Media"

By default all extracted clips are regenerated.  Use ``--set opening`` to only
refresh the opening flight clips, or ``--skip-existing`` to keep clips already
present in the output directory.
"""

from __future__ import annotations

import argparse
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import wave
from pathlib import Path

MAGIC = b"R4CUTV1\0"

# (source AVI file name, output stem).  The names match the original files;
# END.AVI is the classic four-map ending, unrelated to END01..12.
ENDING_CLIPS = [
    ("END.AVI", "end_classic"),
    ("END01.AVI", "ending_01"),
    ("END02.AVI", "ending_02"),
    ("END03.AVI", "ending_03"),
    ("END04.AVI", "ending_04"),
    ("END05.AVI", "ending_05"),
    ("END06.AVI", "ending_06"),
    ("END07.AVI", "ending_07"),
    ("END08.AVI", "ending_08"),
    ("END09.AVI", "ending_09"),
    ("END10.AVI", "ending_10"),
    ("END11.AVI", "ending_11"),
    ("END12.AVI", "ending_12"),
    ("OVER.AVI", "over"),
    ("THANKS.AVI", "thanks"),
]

# Opening show: the four classic maps are reached by their own flight movie,
# while the 2023 "new stage" maps use the generic AIRPLANE.AVI (see
# fcn_00415872 / ref_004750e8 / ref_004637d8 in the original executable).
OPENING_CLIPS = [
    ("FLYTW.AVI", "fly_tw"),
    ("FLYCHINA.AVI", "fly_china"),
    ("FLYJP.AVI", "fly_jp"),
    ("FLYUS.AVI", "fly_us"),
    ("AIRPLANE.AVI", "airplane"),
]

DEFAULT_MEDIA = r"D:\MyGames\大富翁4超时空之旅\dfw4cskzl_136622\Media"
DEFAULT_FFMPEG = r"C:\Users\BLUEOCEAN\.dsh\tools\ffmpeg\bin\ffmpeg.exe"


def probe(ffmpeg: str, path: Path) -> tuple[int, int, float]:
    proc = subprocess.run(
        [ffmpeg, "-hide_banner", "-i", str(path)],
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
        encoding="utf-8",
        errors="replace",
    )
    text = proc.stderr
    size = re.search(r",\s*(\d{2,5})x(\d{2,5})[, ]", text)
    fps = re.search(r"([\d.]+)\s+fps", text)
    if not size or not fps:
        raise RuntimeError(f"cannot read video stream info for {path}:\n{text}")
    return int(size.group(1)), int(size.group(2)), float(fps.group(1))


def wav_duration_ms(path: Path) -> int:
    with wave.open(str(path), "rb") as w:
        rate = w.getframerate()
        if rate <= 0:
            return 0
        return int(round(w.getnframes() * 1000.0 / rate))


def extract_clip(ffmpeg: str, media: Path, out_dir: Path, src_name: str, stem: str,
                 quality: int, work: Path) -> tuple[int, int, int, float, int, int, int]:
    src = media / src_name
    if not src.is_file():
        raise RuntimeError(f"missing source movie: {src}")
    width, height, fps = probe(ffmpeg, src)
    frames_dir = work / stem / "frames"
    frames_dir.mkdir(parents=True, exist_ok=True)
    wav_path = work / stem / f"{stem}.wav"
    subprocess.run(
        [
            ffmpeg, "-v", "error", "-y", "-i", str(src), "-an", "-vsync", "0",
            "-c:v", "mjpeg", "-q:v", str(quality), "-pix_fmt", "yuvj420p",
            str(frames_dir / "f_%06d.jpg"),
        ],
        check=True,
    )
    subprocess.run(
        [
            ffmpeg, "-v", "error", "-y", "-i", str(src), "-vn",
            "-ac", "2", "-ar", "44100", "-c:a", "pcm_s16le", str(wav_path),
        ],
        check=True,
    )
    frames = sorted(frames_dir.glob("*.jpg"))
    if not frames:
        raise RuntimeError(f"no JPEG frames produced for {src_name}")
    sizes = [f.stat().st_size for f in frames]
    video_ms = int(round(len(frames) * 1000.0 / fps))
    audio_ms = wav_duration_ms(wav_path)
    duration_ms = max(video_ms, audio_ms)
    fps_milli = int(round(fps * 1000.0))
    out_r4v = out_dir / f"{stem}.r4v"
    with out_r4v.open("wb") as out:
        out.write(struct.pack("<8sIIIIII", MAGIC, width, height, len(frames), fps_milli,
                              duration_ms, 0))
        out.write(struct.pack(f"<{len(frames)}I", *sizes))
        for f in frames:
            out.write(f.read_bytes())
    shutil.copyfile(wav_path, out_dir / f"{stem}.wav")
    return width, height, len(frames), fps, duration_ms, out_r4v.stat().st_size, audio_ms


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--media-dir", default=os.environ.get("RICH4_MEDIA_DIR", DEFAULT_MEDIA))
    ap.add_argument("--ffmpeg", default=os.environ.get("FFMPEG", DEFAULT_FFMPEG))
    ap.add_argument("--out", default="assets/video")
    ap.add_argument("--work", default="build/cutscene_work")
    ap.add_argument("--quality", type=int, default=5, help="FFmpeg MJPEG q (2 best .. 31 worst)")
    ap.add_argument("--set", choices=("all", "endings", "opening"), default="all",
                    help="which clip group to extract (default: all)")
    ap.add_argument("--skip-existing", action="store_true",
                    help="keep clips whose .r4v and .wav already exist")
    args = ap.parse_args()

    media = Path(args.media_dir)
    out_dir = Path(args.out)
    work = Path(args.work)
    out_dir.mkdir(parents=True, exist_ok=True)
    work.mkdir(parents=True, exist_ok=True)
    ffmpeg = args.ffmpeg
    if not Path(ffmpeg).is_file():
        found = shutil.which("ffmpeg")
        if not found:
            print(f"ffmpeg not found: {ffmpeg}", file=sys.stderr)
            return 1
        ffmpeg = found

    clips = {
        "all": ENDING_CLIPS + OPENING_CLIPS,
        "endings": ENDING_CLIPS,
        "opening": OPENING_CLIPS,
    }[args.set]
    total_clips = 0
    total_frames = 0
    total_video = 0
    total_audio = 0
    for src_name, stem in clips:
        if args.skip_existing and (out_dir / f"{stem}.r4v").is_file() and (out_dir / f"{stem}.wav").is_file():
            print(f"{stem}: kept existing")
            continue
        try:
            w, h, n, fps, dur, vbytes, audio_ms = extract_clip(
                ffmpeg, media, out_dir, src_name, stem, args.quality, work)
        except Exception as exc:  # noqa: BLE001 - report every clip and continue
            print(f"{src_name}: FAILED: {exc}", file=sys.stderr)
            return 1
        total_clips += 1
        total_frames += n
        total_video += vbytes
        total_audio += (out_dir / f"{stem}.wav").stat().st_size
        print(f"{stem}: {w}x{h} {fps:g}fps {n} frames, {dur/1000:.1f}s, "
              f"r4v {vbytes/1e6:.2f}MB, wav {audio_ms/1000:.1f}s")
        # The temporary JPEG/WAV files are no longer needed.
        shutil.rmtree(work / stem, ignore_errors=True)
    print(f"total: {total_clips} clips, {total_frames} frames, "
          f"{total_video/1e6:.1f}MB video + {total_audio/1e6:.1f}MB audio")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
