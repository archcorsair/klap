#!/usr/bin/env python3
"""Check the CMake-built bounded writer without desktop capture."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile


def run(args, **kwargs):
    result = subprocess.run(args, text=True, capture_output=True, **kwargs)
    if result.returncode:
        raise RuntimeError(f"Command failed: {args}\n{result.stdout}\n{result.stderr}")
    return result


parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("writer", type=Path)
parser.add_argument("pixels", type=Path)
parser.add_argument("--pixel-mode", help="Run one focused RGB regression instead of the full writer suite")
args = parser.parse_args()
executable = args.writer.resolve(strict=True)
pixels = args.pixels.resolve(strict=True)
environment = dict(os.environ, QT_QPA_PLATFORM="offscreen")
with tempfile.TemporaryDirectory(prefix="klap-writer-check-") as directory:
    build = Path(directory)

    def run_bytes(args):
        result = subprocess.run(args, capture_output=True)
        assert result.returncode == 0, result.stderr
        return result.stdout

    def inspect(path):
        result = run(["ffprobe", "-v", "error", "-count_frames", "-show_packets",
                      "-show_streams", "-show_format", "-of", "json", str(path)])
        data = json.loads(result.stdout)
        stream = data["streams"][0]
        assert (stream["width"], stream["height"], stream["pix_fmt"]) == (322, 242, "yuv420p")
        assert stream["codec_name"] == "h264" and len(data["streams"]) == 1
        packets = data["packets"]
        durations = [float(packet["duration_time"]) for packet in packets]
        timestamps = [float(packet["pts_time"]) for packet in packets]
        assert all(duration > 0 for duration in durations)
        assert all(right > left for left, right in zip(timestamps, timestamps[1:]))
        assert all(packet["pts"] == packet["dts"] for packet in packets)
        run(["ffmpeg", "-v", "error", "-i", str(path), "-f", "null", "-"])
        return int(stream["nb_read_frames"]), float(data["format"]["duration"]), durations

    for mode in ([] if args.pixel_mode else ["paced", "gaps", "flood", "restart", "crash", "resize"]):
        path = build / f"{mode}.mp4"
        result = run([str(executable), mode, str(path)], env=environment, timeout=15)
        if mode == "resize":
            data = json.loads(run(["ffprobe", "-v", "error", "-show_streams", "-of", "json",
                                   str(path)]).stdout)
            assert len(data["streams"]) == 1
            stream = data["streams"][0]
            assert (stream["codec_name"], stream["width"], stream["height"]) == ("h264", 320, 240)
            run(["ffmpeg", "-v", "error", "-i", str(path), "-f", "null", "-"])
            check = subprocess.run(["ffmpeg", "-v", "error", "-i", str(path), "-f", "null", "-"],
                                   text=True, capture_output=True)
            assert check.returncode == 0 and not check.stderr.strip(), check.stderr

            def sample(seconds):
                raw = run_bytes(["ffmpeg", "-v", "error", "-ss", str(seconds), "-i", str(path),
                                 "-frames:v", "1", "-pix_fmt", "rgb24", "-f", "rawvideo", "-"])
                assert len(raw) == 320 * 240 * 3
                return lambda x, y: tuple(raw[(y * 320 + x) * 3:(y * 320 + x) * 3 + 3])

            def near(actual, expected):
                return all(abs(a - b) < 40 for a, b in zip(actual, expected))

            narrow = sample(0.75)  # 160x240 green, pillarboxed
            assert near(narrow(160, 120), (0, 255, 0)), narrow(160, 120)
            assert near(narrow(20, 120), (0, 0, 0)) and near(narrow(300, 120), (0, 0, 0))
            wide = sample(1.25)  # 640x240 blue, letterboxed to 320x120
            assert near(wide(160, 120), (0, 0, 255)), wide(160, 120)
            assert near(wide(160, 10), (0, 0, 0)) and near(wide(160, 230), (0, 0, 0))
            print("PASS resize: constant 320x240 H.264, decodes cleanly, frames fitted with black bars")
            continue
        frames, duration, durations = inspect(path)
        if mode == "crash":
            assert frames >= 90 and 3 <= duration <= 4.5, (frames, duration)
        else:
            assert abs(duration - 3) < 0.001, (frames, duration)
        if mode == "paced":
            assert 87 <= frames <= 90, frames
        if mode == "gaps":
            assert frames == 3 and durations == [1, 1, 1], durations
        if mode == "restart":
            second_frames, second_duration, _ = inspect(Path(str(path) + ".second.mp4"))
            assert second_frames == 1 and second_duration == 3
        previous = path.read_bytes()
        refused = subprocess.run([str(executable), "flood", str(path)], env=environment,
                                 text=True, capture_output=True, timeout=15)
        assert refused.returncode != 0 and path.read_bytes() == previous
        print(f"PASS {mode}: frames={frames} duration={duration:.3f}s; decode and no-overwrite")

    pixel_modes = ["qimage-rgb32", "xrgb", "xbgr", "bgrx", "rgbx", "bgra", "rgba", "alpha", "alpha-tail"]
    alternating_modes = ["alternating-bgra", "alternating-bgra-odd", "alternating-bgra-rotated",
                         "alternating-bgra-premultiplied"]
    if args.pixel_mode and args.pixel_mode not in pixel_modes + alternating_modes:
        parser.error(f"unknown pixel mode: {args.pixel_mode}")
    if args.pixel_mode:
        pixel_modes = [args.pixel_mode] if args.pixel_mode in pixel_modes else []
        alternating_modes = [args.pixel_mode] if args.pixel_mode in alternating_modes else []
    for mode in pixel_modes:
        path = build / f"pixels-{mode}.mp4"
        run([str(pixels), mode, str(path)], env=environment, timeout=15)
        decoded = subprocess.run(["ffmpeg", "-v", "error", "-i", str(path), "-frames:v", "1",
                                  "-pix_fmt", "rgb24", "-f", "rawvideo", "-"],
                                 check=True, capture_output=True).stdout
        assert len(decoded) == 320 * 240 * 3
        # Screen RGB channels are preserved regardless of alpha bytes.
        value = 255
        for x, y, expected in [(80, 60, (value, 0, 0)), (240, 60, (0, value, 0)),
                               (80, 180, (0, 0, value)), (240, 180, (value, value, value))]:
            offset = (y * 320 + x) * 3
            actual = tuple(decoded[offset:offset + 3])
            assert all(abs(left - right) < 12 for left, right in zip(actual, expected)), (mode, actual, expected)
        print(f"PASS {mode}: decoded RGB channels, conversion path, shared readonly map and timestamps")

    for mode in alternating_modes:
        path = build / f"{mode}.mp4"
        run([str(pixels), mode, str(path)], env=environment, timeout=15)
        reference = json.loads(Path(str(path) + ".reference.json").read_text())
        references = reference["frames"]
        width, height = reference["width"], reference["height"]
        decoded = subprocess.run(["ffmpeg", "-v", "error", "-i", str(path), "-pix_fmt", "rgb24",
                                  "-f", "rawvideo", "-"], check=True, capture_output=True).stdout
        frame_bytes = width * height * 3
        assert len(decoded) == len(references) * frame_bytes
        border_colors = []
        for index, colors in enumerate(references):
            for (x, y), expected in zip([(60, 16), (60, 60), (160, 120)], colors):
                offset = index * frame_bytes + (y * width + x) * 3
                actual = tuple(decoded[offset:offset + 3])
                assert all(abs(a - b) < 12 for a, b in zip(actual, expected)), (mode, index, actual, expected)
                if y == 16:
                    border_colors.append(actual)
        if not mode.endswith("premultiplied"):
            assert all(max(c[channel] for c in border_colors) - min(c[channel] for c in border_colors) < 6
                       for channel in range(3)), (mode, border_colors)
        print(f"PASS {mode}: captured border RGB preserved without cache prewarming; source unchanged")
