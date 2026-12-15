#!/usr/bin/env python3
"""Check the actual format gate and Qt recording without desktop permission UI."""
import json
import hashlib
import os
from pathlib import Path
import subprocess
import sys
import re
import tempfile

binary = Path(sys.argv[1]).resolve()
data_root = Path(tempfile.mkdtemp(prefix="klap-capture-data-"))
environment = dict(os.environ, QT_QPA_PLATFORM="offscreen", QT_QUICK_BACKEND="software",
                   QT_FORCE_STDERR_LOGGING="1", XDG_DATA_HOME=str(data_root), XDG_CONFIG_HOME=str(data_root / "config"),
                   XDG_CACHE_HOME=str(data_root / "cache"), XDG_STATE_HOME=str(data_root / "state"))


def run(args, env=environment):
    result = subprocess.run(args, env=env, capture_output=True, text=True, timeout=25)
    if result.returncode:
        raise RuntimeError(result.stdout + result.stderr)
    return result


gate = run([str(binary), "--check-capture-format"])
assert "CAPTURE_FORMAT H264/MP4 supported" in gate.stdout
print("PASS: actual capture-format gate accepts H.264/MP4")
selector = run([str(binary), "--selector-test"])
assert "PASS: custom selector opens" in selector.stdout
print(selector.stdout.strip())
frame = run([str(binary), "--frame-test"])
assert "PASS: recording frame" in frame.stdout
print(frame.stdout.strip())
recording = run([str(binary), "--record-test"])
log_fd, log_path = tempfile.mkstemp(prefix="klap-capture-check-", suffix=".log")
os.close(log_fd)
log = Path(log_path)
log.write_text(recording.stdout + recording.stderr)
path = next(line.split("=", 1)[1] for line in recording.stdout.splitlines()
            if line.startswith("RECORD_TEST_PATH="))
previous = next(line.split("=", 1)[1] for line in recording.stdout.splitlines()
                if line.startswith("RECORD_TEST_PREVIOUS_PATH="))
scratch = next(line.split("=", 1)[1] for line in recording.stdout.splitlines()
               if line.startswith("RECORD_TEST_SCRATCH_PATH="))
assert previous != scratch and not Path(previous).exists() and not Path(scratch).exists()
assert Path(path).stat().st_size > 0
print("PASS: the same recorder captures twice; replaced and exited scratch captures are deleted")
metadata = json.loads(run(["ffprobe", "-v", "error", "-count_frames", "-show_streams",
                           "-show_format", "-of", "json", path]).stdout)
streams = metadata["streams"]
assert len(streams) == 1 and streams[0]["codec_type"] == "video"
video = streams[0]
assert video["codec_name"] == "h264"
assert (video["width"], video["height"]) == (320, 240)
wall_ms = int(re.search(r"CAPTURE_STOP wall_ms=(\d+)", recording.stdout)[1])
print(f"Evidence file: {path}; log: {log}")
print(f"Timing: wall={wall_ms / 1000:.3f}s file={video['duration']}s frames={video['nb_read_frames']}")
assert abs(float(video["duration"]) - 3.0) < 0.06, "Recording stretched or lost its stationary tail"
assert abs(float(video["duration"]) - wall_ms / 1000) < 0.06, "Playback does not match elapsed time"
assert video["pix_fmt"] == "yuv420p", video["pix_fmt"]
assert 85 <= int(video["nb_read_frames"]) <= 95
decoded = run(["ffmpeg", "-nostdin", "-v", "error", "-i", path, "-f", "null", "-"])
assert not decoded.stderr.strip(), decoded.stderr
# Inspect actual decoded colors: transition near one second, stationary green tail.
for seconds, channel in ((0.5, 0), (1.5, 1), (2.8, 1)):
    sample = subprocess.run(["ffmpeg", "-nostdin", "-v", "error", "-ss", str(seconds),
                             "-i", path, "-frames:v", "1", "-vf", "scale=1:1",
                             "-pix_fmt", "rgb24", "-f", "rawvideo", "-"],
                            capture_output=True, timeout=10, check=True).stdout
    assert len(sample) == 3 and sample[channel] > 200, (seconds, sample)
layout = run([str(binary), "--layout-test", "--input", path])
assert "PASS: full video remains unobscured" in layout.stdout
print(layout.stdout.strip())
preview = run([str(binary), "--preview-test", "--input", path])
assert "PASS: user pause sticks; resumed playback loops the selection" in preview.stdout
print("PASS: preview starts playing the entire clip, loops the selection, and honours pause")
print("PASS: high-rate untimestamped input and one-second stationary tail retain real-time playback")
print(f"Observed timing: duration={video['duration']} s, FPS={video['avg_frame_rate']}, pixels={video['pix_fmt']}")
# The native Wayland picker remains a separate desktop acceptance check.
warnings = [line for line in recording.stderr.splitlines() if "invalid duration" in line or "Invalid frameRate" in line]
assert not warnings, warnings
print("PASS: no invalid frame or packet-duration warnings")
# Exercise real controller recording and UI shell transitions in separate data.
# No desktop capture, user recordings, or system file dialogs are involved.
shell_environment = dict(environment, XDG_DATA_HOME=str(data_root / "shell-data"),
                         XDG_CONFIG_HOME=str(data_root / "shell-config"))
shell = run([str(binary), "--shell-test"], shell_environment)
assert "PASS: empty startup" in shell.stdout
assert "PASS: busy quit reveals Stop" in shell.stdout
restored_shell = run([str(binary), "--shell-test", "--input", path])
assert "PASS: restored source opens editor" in restored_shell.stdout
print("PASS: tray-first startup, reachable Stop, reopenable editor and cancelled quit")

ui_output = data_root / "editor export.mp4"
original_hash = hashlib.sha256(Path(path).read_bytes()).hexdigest()
ui_environment = dict(environment, XDG_DATA_HOME=str(data_root / "ui-data"),
                      XDG_CONFIG_HOME=str(data_root / "ui-config"))
ui_export = run([str(binary), "--input", path, "--ui-export-test", str(ui_output)], ui_environment)
assert "PASS: editor File option" in ui_export.stdout
ui_metadata = json.loads(run(["ffprobe", "-v", "error", "-count_frames", "-show_streams",
                              "-of", "json", str(ui_output)]).stdout)["streams"][0]
assert ui_metadata["codec_name"] == "h264" and ui_metadata["avg_frame_rate"] == "24/1", ui_metadata
# The editor selected High quality at 50%: half of the 320x240 source.
assert (ui_metadata["width"], ui_metadata["height"]) == (160, 120), ui_metadata
assert int(ui_metadata["nb_read_frames"]) == 48 and abs(float(ui_metadata["duration"]) - 2.0) < 0.001, ui_metadata
assert hashlib.sha256(Path(path).read_bytes()).hexdigest() == original_hash
print("PASS: editor options export a 2-second trim at 24 FPS, High quality and 50% size (160x120) through file acceptance; original is unchanged")
