#!/usr/bin/env python3
"""Reproducible CPU-frame writer benchmark; no desktop permission or capture."""
import argparse
import json
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--width", type=int, default=3840)
parser.add_argument("--height", type=int, default=2160)
parser.add_argument("--seconds", type=int, default=4)
parser.add_argument("--runs", type=int, default=3)
parser.add_argument("--source", type=Path, default=Path(__file__).resolve().parent.parent / "src")
parser.add_argument("--output", type=Path, help="Save benchmark JSON records")
args = parser.parse_args()
source = args.source.resolve()
environment = dict(os.environ, QT_QPA_PLATFORM="offscreen")


def run(command, **kwargs):
    result = subprocess.run(command, text=True, capture_output=True, **kwargs)
    if result.returncode:
        raise RuntimeError(f"{command}\n{result.stdout}\n{result.stderr}")
    return result


records = []
with tempfile.TemporaryDirectory(prefix="klap-writer-benchmark-") as directory:
    build = Path(directory)
    flags = shlex.split(run(["pkg-config", "--cflags", "--libs", "Qt6Core", "Qt6Gui",
                             "Qt6Multimedia", "libavcodec", "libavformat", "libswscale", "libavutil"]).stdout)
    libexec = run(["pkg-config", "--variable=libexecdir", "Qt6Core"]).stdout.strip()
    run([str(Path(libexec) / "moc"), str(source / "capturewriter.h"), "-o", str(build / "writer_moc.cpp")])
    binary = build / "writer-benchmark"
    run(["c++", "-O2", "-DNDEBUG", "-std=c++20", "-fPIC", "-pthread", "-Wall", "-Wextra", "-Wpedantic",
         str(source / "capturewriter.cpp"), str(Path(__file__).resolve().parent / "writer_benchmark.cpp"),
         str(build / "writer_moc.cpp"), "-I", str(source), *flags, "-o", str(binary)])
    for repetition in range(args.runs):
        path = build / f"recording-{repetition}.mp4"
        result = run([str(binary), str(path), str(args.width), str(args.height), str(args.seconds)],
                     env=environment, timeout=args.seconds + 15)
        record = json.loads(result.stdout.strip())
        metadata = json.loads(run(["ffprobe", "-v", "error", "-count_frames", "-show_packets",
                                   "-show_streams", "-show_format", "-of", "json", str(path)]).stdout)
        stream = metadata["streams"][0]
        assert stream["pix_fmt"] == "yuv420p" and stream["codec_name"] == "h264"
        assert int(stream["nb_read_frames"]) == record["encoded_frames"]
        assert abs(float(metadata["format"]["duration"]) - args.seconds) < 0.001
        packets = metadata["packets"]
        assert all(float(packet["duration_time"]) > 0 and packet["pts"] == packet["dts"] for packet in packets)
        timestamps = [int(packet["pts"]) for packet in packets]
        assert all(right > left for left, right in zip(timestamps, timestamps[1:]))
        run(["ffmpeg", "-v", "error", "-i", str(path), "-f", "null", "-"])
        decoded = subprocess.run(["ffmpeg", "-v", "error", "-i", str(path), "-frames:v", "1",
                                  "-pix_fmt", "rgb24", "-f", "rawvideo", "-"],
                                 capture_output=True, check=True).stdout
        assert len(decoded) == args.width * args.height * 3
        for x, y, expected in [(32, 32, (255, 0, 0)), (args.width - 32, 32, (0, 255, 0)),
                               (32, args.height - 32, (0, 0, 255)),
                               (args.width - 32, args.height - 32, (255, 255, 255))]:
            offset = (y * args.width + x) * 3
            actual = tuple(decoded[offset:offset + 3])
            assert all(abs(a - b) < 12 for a, b in zip(actual, expected)), (actual, expected)
        records.append(record)
        print(json.dumps(record, sort_keys=True), flush=True)
if args.output:
    args.output.write_text(json.dumps(records, indent=2) + "\n")
