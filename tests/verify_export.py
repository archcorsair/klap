#!/usr/bin/env python3
"""Exercise the controller's real export path with a disposable odd-sized fixture."""
import hashlib
import configparser
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile


binary = Path(sys.argv[1]).resolve()
root = Path(tempfile.mkdtemp(prefix="klap-export-check-"))
source = root / "odd source.mkv"
output = root / "trimmed output.mp4"
(root / "tmp").mkdir()
environment = dict(os.environ, TMPDIR=str(root / "tmp"), QT_QPA_PLATFORM="offscreen", XDG_DATA_HOME=str(root / "data"), XDG_CONFIG_HOME=str(root / "config"),
                   XDG_CACHE_HOME=str(root / "cache"))


def run(args, expected=0):
    result = subprocess.run(args, env=environment, capture_output=True, timeout=180)
    if result.returncode != expected:
        raise RuntimeError(f"Command failed ({result.returncode}): {args}\n"
                           + result.stderr.decode(errors="replace"))
    return result


def export(path, start="733", end="2933", fps="15", expected=0):
    return run([str(binary), "--input", str(source), "--export", str(path),
                "--start-ms", start, "--end-ms", end, "--fps", fps], expected)


try:
    run(["ffmpeg", "-nostdin", "-hide_banner", "-loglevel", "error", "-f", "lavfi",
         "-i", "testsrc=size=321x241:rate=30:duration=4", "-c:v", "ffv1", str(source)])
    original_hash = hashlib.sha256(source.read_bytes()).hexdigest()
    export(output)
    settings = configparser.ConfigParser()
    settings.read(root / "config/klap/klap.conf")
    assert settings.getint("export", "fps") == 15
    assert settings.get("export", "folder") == str(root)
    print("PASS: successful export remembers FPS and destination folder")
    metadata = json.loads(run(["ffprobe", "-v", "error", "-count_frames", "-show_streams",
                               "-show_format", "-of", "json", str(output)]).stdout)
    streams = metadata["streams"]
    video = streams[0]
    assert len(streams) == 1 and video["codec_type"] == "video", streams
    assert video["codec_name"] == "h264" and video["pix_fmt"] == "yuv420p", video
    assert (video["width"], video["height"]) == (322, 242), video
    assert video["avg_frame_rate"] == "15/1", video
    assert int(video["nb_read_frames"]) == 33, video
    assert abs(float(video["duration"]) - 2.2) < 0.001, video
    run(["ffmpeg", "-nostdin", "-v", "error", "-i", str(output), "-f", "null", "-"])
    print("PASS: non-keyframe trim 0.733–2.933 s, 15 FPS, 33 frames, 2.200 s")
    print("PASS: odd-sized 321×241 source becomes 322×242 H.264/yuv420p MP4 without audio")

    def rgb_frame(path, seconds):
        return run(["ffmpeg", "-nostdin", "-v", "error", "-i", str(path),
                    "-ss", str(seconds), "-frames:v", "1", "-vf", "crop=320:240:0:0",
                    "-f", "rawvideo", "-pix_fmt", "rgb24", "-"]).stdout

    # Validate actual content at both trim boundaries, not just duration metadata.
    for label, exported_time, source_time in [("first", 0, 0.733), ("last", 32 / 15, 0.733 + 32 / 15)]:
        actual = rgb_frame(output, exported_time)
        reference = rgb_frame(source, source_time)
        assert len(actual) == len(reference) == 320 * 240 * 3
        mae = sum(abs(a - b) for a, b in zip(actual, reference)) / len(actual)
        assert mae < 8, (label, mae)
        print(f"PASS: {label} exported frame matches source near trim boundary (RGB MAE {mae:.2f}/255)")

    original_output = hashlib.sha256(output.read_bytes()).hexdigest()
    export(output, expected=1)
    assert hashlib.sha256(output.read_bytes()).hexdigest() == original_output
    export(root / "missing-parent" / "failure.mp4", expected=1)
    export(root / "invalid-range.mp4", start="2000", end="1000", expected=1)
    assert hashlib.sha256(source.read_bytes()).hexdigest() == original_hash
    assert not list(root.glob(".klap-*.mp4"))
    print("PASS: existing destination protected; unwritable destination and invalid trim preserve source")

    # ---- Quality presets, scaling and fit-to-size on noisy 1280x720 sources ----
    # A moderately noisy source separates the presets and lets x264's two-pass ABR
    # converge; a very noisy one cannot reach a small target and exercises the note.
    noisy = root / "noisy.mkv"
    heavy = root / "heavy noise.mkv"
    for fixture, strength in [(noisy, 10), (heavy, 40)]:
        run(["ffmpeg", "-nostdin", "-hide_banner", "-loglevel", "error", "-f", "lavfi", "-i",
             f"testsrc2=size=1280x720:rate=30,noise=alls={strength}:allf=t", "-t", "4",
             "-c:v", "ffv1", str(fixture)])
    noisy_hash = hashlib.sha256(noisy.read_bytes()).hexdigest()
    assert not (settings.has_section("export") and settings.has_option("export", "quality")), \
        "defaults must not need stored preferences"

    def options(path, src=noisy, quality="balanced", scale="100", extra=(), end="4000", fps="30"):
        """Always pass quality and scale: preferences persist between runs."""
        result = run([str(binary), "--input", str(src), "--export", str(path), "--start-ms", "0",
                      "--end-ms", end, "--fps", fps, "--quality", quality, "--scale", scale, *extra])
        text = (result.stdout + result.stderr).decode(errors="replace")
        reported = [int(line.split("=")[1]) for line in text.splitlines() if line.startswith("EXPORT_BYTES=")]
        assert len(reported) == 1, text
        assert reported[0] == path.stat().st_size, (reported, path.stat().st_size)
        return reported[0], text

    def stream(path):
        run(["ffmpeg", "-nostdin", "-v", "error", "-i", str(path), "-f", "null", "-"])  # decodes cleanly
        info = json.loads(run(["ffprobe", "-v", "error", "-show_streams", "-of", "json", str(path)]).stdout)
        assert len(info["streams"]) == 1, info
        return info["streams"][0]

    sizes = {}
    for quality in ("small", "balanced", "high"):
        target = root / f"quality-{quality}.mp4"
        sizes[quality], text = options(target, quality=quality)
        video = stream(target)
        assert video["codec_name"] == "h264" and video["pix_fmt"] == "yuv420p", video
        assert (video["width"], video["height"]) == (1280, 720), video
        assert f"quality={quality} scale=100" in text, text
    assert sizes["small"] < sizes["balanced"] < sizes["high"], sizes
    print(f"PASS: quality presets order by size, small {sizes['small']} < balanced {sizes['balanced']} "
          f"< high {sizes['high']} bytes; all decode as h264/yuv420p")
    print("PASS: EXPORT_BYTES equals the real file size for every export")

    for scale, expected in [("50", (640, 360)), ("75", (960, 540))]:
        target = root / f"scale-{scale}.mp4"
        options(target, quality="small", scale=scale)
        video = stream(target)
        assert (video["width"], video["height"]) == expected, (scale, video)
        assert video["codec_name"] == "h264" and video["pix_fmt"] == "yuv420p", video
    print("PASS: scale 50 gives 640x360 and scale 75 gives 960x540 from 1280x720")
    odd_scaled = root / "odd-scaled.mp4"
    options(odd_scaled, src=source, quality="small", scale="50", end="2000")
    video = stream(odd_scaled)
    assert (video["width"], video["height"]) == (160, 120), video
    print("PASS: scale 50 on the odd 321x241 source gives even 160x120")

    fit_target = root / "fit.mp4"
    fit_bytes, text = options(fit_target, extra=["--max-size-mb", "1"])
    video = stream(fit_target)
    assert video["codec_name"] == "h264" and video["pix_fmt"] == "yuv420p", video
    assert 500_000 <= fit_bytes <= 1_000_000, fit_bytes
    assert "bitrate_kbps=1840" in text and "max_size_mb=1" in text, text
    assert "slightly larger than the target" not in text, text
    print(f"PASS: max size 1 MB over 4 s is {fit_bytes} bytes (500000-1000000), decodes, bitrate 1840 kbps")

    heavy_target = root / "heavy-fit.mp4"
    heavy_bytes, text = options(heavy_target, src=heavy, extra=["--max-size-mb", "1"])
    stream(heavy_target)
    assert heavy_bytes <= 1_000_000, heavy_bytes
    assert "slightly larger than the target" not in text, text
    print(f"PASS: heavily noisy footage still fits a 1 MB target ({heavy_bytes} bytes) with the bitrate cap")

    ignored_target = root / "quality-ignored.mp4"
    ignored_bytes, text = options(ignored_target, quality="high", extra=["--max-size-mb", "1"])
    stream(ignored_target)
    assert ignored_bytes <= 1_000_000 and "bitrate_kbps=1840" in text, (ignored_bytes, text)
    assert ignored_bytes < sizes["high"], (ignored_bytes, sizes["high"])
    print(f"PASS: quality high is ignored while a 1 MB max size is set ({ignored_bytes} bytes, high alone {sizes['high']})")

    leftovers = [p for pattern in ("*.log", "*.mbtree", "x264*", ".klap-*.mp4") for p in root.rglob(pattern)]
    assert not leftovers, leftovers
    assert not list((root / "tmp").iterdir()), list((root / "tmp").iterdir())
    print("PASS: no pass-log files, temporary folders or .klap-* partials remain after fit-to-size exports")

    preferences = root / "persisted.mp4"
    options(preferences, quality="high", scale="75", extra=["--max-size-mb", "25"], end="500")
    settings = configparser.ConfigParser()
    settings.read(root / "config/klap/klap.conf")
    assert (settings.getint("export", "quality"), settings.getint("export", "scale"),
            settings.getint("export", "maxSizeMb")) == (2, 75, 25), dict(settings["export"])
    print("PASS: quality high, scale 75 and max size 25 MB persist as export/quality=2, export/scale=75, export/maxSizeMb=25")
    reloaded = root / "reloaded.mp4"
    result = run([str(binary), "--input", str(noisy), "--export", str(reloaded), "--start-ms", "0",
                  "--end-ms", "500", "--fps", "30"])
    text = (result.stdout + result.stderr).decode(errors="replace")
    assert "quality=fit scale=75 max_size_mb=25" in text, text
    assert (stream(reloaded)["width"], stream(reloaded)["height"]) == (960, 540)
    print("PASS: a later run with no options reloads the saved max size and scale")
    unlimited = root / "unlimited.mp4"
    options(unlimited, quality="high", scale="75", extra=["--max-size-mb", "0"], end="500")
    settings.read(root / "config/klap/klap.conf")
    assert settings.getint("export", "maxSizeMb") == 0, dict(settings["export"])
    result = run([str(binary), "--input", str(noisy), "--export", str(root / "unlimited2.mp4"), "--start-ms", "0",
                  "--end-ms", "500", "--fps", "30"])
    text = (result.stdout + result.stderr).decode(errors="replace")
    assert "quality=high scale=75 max_size_mb=0 bitrate_kbps=0" in text, text
    print("PASS: --max-size-mb 0 clears the limit and the next run exports by quality (high) again")
    run([str(binary), "--input", str(noisy), "--export", str(root / "bad2.mp4"), "--start-ms", "0",
         "--end-ms", "500", "--max-size-mb", "1001"], expected=2)
    run([str(binary), "--input", str(noisy), "--export", str(root / "bad3.mp4"), "--start-ms", "0",
         "--end-ms", "500", "--quality", "fit"], expected=2)
    assert not (root / "bad2.mp4").exists() and not (root / "bad3.mp4").exists()
    invalid = run([str(binary), "--input", str(noisy), "--export", str(root / "bad.mp4"), "--start-ms", "0",
                   "--end-ms", "500", "--scale", "60"], expected=2)
    assert not (root / "bad.mp4").exists()
    assert hashlib.sha256(noisy.read_bytes()).hexdigest() == noisy_hash
    print("PASS: invalid scale is rejected without writing output; sources unchanged")
    print(f"Evidence files: {root}")
except Exception:
    print(f"Failure evidence retained: {root}", file=sys.stderr)
    raise
