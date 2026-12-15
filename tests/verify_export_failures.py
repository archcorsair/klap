#!/usr/bin/env python3
"""Check real AppController export failure, cancellation, retry, and publication races.

Uses the caller built by CMake. Does not capture the desktop, access the
clipboard, or touch the user's capture directory.
"""
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


if len(sys.argv) != 2:
    raise SystemExit("Usage: verify_export_failures.py CALLER")
caller = Path(sys.argv[1]).resolve(strict=True)
work = Path(tempfile.mkdtemp(prefix="klap-export-failures-"))
scratch = work / "tmp"
scratch.mkdir()
env = dict(os.environ, TMPDIR=str(scratch), QT_QPA_PLATFORM="offscreen", XDG_DATA_HOME=str(work / "data"), XDG_CONFIG_HOME=str(work / "config"),
           XDG_CACHE_HOME=str(work / "cache"))
failures = []


def run(args, **kwargs):
    return subprocess.run(args, env=env, capture_output=True, timeout=60, **kwargs)


def checked(args):
    result = run(args)
    if result.returncode:
        raise RuntimeError(result.stderr.decode(errors="replace"))
    return result.stdout


try:
    source = work / "source.mkv"
    checked(["ffmpeg", "-nostdin", "-v", "error", "-f", "lavfi", "-i",
             "color=red:size=64x64:rate=30:duration=1", "-c:v", "ffv1", str(source)])
    original_hash = hashlib.sha256(source.read_bytes()).hexdigest()
    real_path = env["PATH"]
    ffmpeg = shutil.which("ffmpeg")
    fake = work / "bin"
    fake.mkdir()
    (fake / "ffmpeg").write_text('''#!/usr/bin/python3
import os, pathlib, signal, subprocess, sys, time
mode = os.environ["KLAP_FFMPEG_FAILURE"]
partial = pathlib.Path(sys.argv[-1])
args = sys.argv[1:]
if "-passlogfile" in args:
    # Behave like x264 two-pass: leave pass-log files next to the requested prefix.
    prefix = args[args.index("-passlogfile") + 1]
    pathlib.Path(prefix + "-0.log").write_text("stats")
    pathlib.Path(prefix + "-0.log.mbtree").write_text("tree")
if mode == "pass2fail":
    if args[args.index("-pass") + 1] == "2":
        partial.write_bytes(b"owned partial")
        sys.exit(7)
    sys.exit(subprocess.call([os.environ["KLAP_REAL_FFMPEG"], *args]))
if mode == "race":
    pathlib.Path(os.environ["KLAP_RACE_DESTINATION"]).write_bytes(b"concurrent destination")
    sys.exit(subprocess.call([os.environ["KLAP_REAL_FFMPEG"], *sys.argv[1:]]))
if str(partial) != "/dev/null":
    partial.write_bytes(b"owned partial")
if mode == "sleep":
    time.sleep(20)
elif mode == "crash":
    os.kill(os.getpid(), signal.SIGKILL)
else:
    sys.exit(7)
''')
    (fake / "ffmpeg").chmod(0o755)
    managed = work / "cache" / "klap-export-failure-check" / "captures"
    (managed / "nested").mkdir(parents=True)
    managed_alias = work / "captures-alias"
    managed_alias.symlink_to(managed, target_is_directory=True)
    protected_destinations = {
        "managed-direct": managed / "user-export.mp4",
        "managed-nested": managed / "nested" / "user-export.mp4",
        "managed-alias": managed_alias / "alias-export.mp4",
    }

    cases = [
        ("empty", "real"),
        ("failed-start", "missing"),
        ("nonzero", "nonzero"),
        ("crash", "crash"),
        ("cancel-now", "sleep"),
        ("cancel-running", "sleep"),
        ("retry", "nonzero"),
        ("race", "race"),
        ("fit-cancel", "sleep"),
        ("fit-nonzero", "nonzero"),
        ("fit-pass2", "pass2fail"),
        ("managed-direct", "real"),
        ("managed-nested", "real"),
        ("managed-alias", "real"),
    ]
    for mode, backend in cases:
        destination = protected_destinations.get(mode, work / f"{mode}.mp4")
        env["PATH"] = real_path if backend == "real" else (
            str(work / "missing-bin") if backend == "missing" else str(fake))
        env["KLAP_FFMPEG_FAILURE"] = backend
        env["KLAP_REAL_FFMPEG"] = ffmpeg
        env["KLAP_RACE_DESTINATION"] = str(destination)
        result = run([str(caller), mode, str(source), str(destination), real_path])
        reports = [json.loads(line) for line in result.stdout.splitlines() if line.startswith(b"{")]
        errors = []
        if result.returncode or len(reports) != (2 if mode == "retry" else 1):
            errors.append(f"exit={result.returncode}, reports={reports}")
        elif reports[0] != {"completion": 1, "success": False, "path": "", "unsaved": True,
                           "state": "Ready", "busy": False, "source_preserved": True}:
            errors.append(f"unexpected failure state: {reports[0]}")
        if mode == "retry" and len(reports) == 2:
            retry = reports[1]
            if not retry["success"] or retry["busy"] or retry["unsaved"] or not retry["source_preserved"]:
                errors.append(f"retry failed: {retry}")
            elif not Path(retry["path"]).is_file():
                errors.append("retry output is absent")
            else:
                saved_path = env["PATH"]
                env["PATH"] = real_path
                metadata = json.loads(checked(["ffprobe", "-v", "error", "-count_packets",
                    "-show_streams", "-of", "json", retry["path"]]))
                env["PATH"] = saved_path
                streams = metadata["streams"]
                if len(streams) != 1 or streams[0]["codec_type"] != "video" or int(streams[0].get("nb_read_packets", 0)) < 1:
                    errors.append("retry output contains no video packets")
        if mode == "race":
            if not destination.exists() or destination.read_bytes() != b"concurrent destination":
                errors.append("concurrent destination was changed")
        elif destination.exists():
            errors.append("failed/cancelled export was published")
        if list(work.rglob(".klap-*.mp4")):
            errors.append("owned partial was not removed")
        if list(scratch.iterdir()) or list(work.rglob("x264*")) or list(work.rglob("*.mbtree")):
            errors.append("two-pass log folder was not removed")
        if hashlib.sha256(source.read_bytes()).hexdigest() != original_hash:
            errors.append("source was modified")
        (work / f"{mode}.stderr").write_bytes(result.stderr)
        if errors:
            failures.append(f"{mode}: {'; '.join(errors)}")
            print(f"FAIL: {failures[-1]}")
        else:
            print(f"PASS: {mode} preserves source/unsaved state and removes only owned partial"
                  + ("; retry succeeds" if mode == "retry" else ""))
    print(f"Evidence files: {work}")
    if failures:
        sys.exit(1)
except Exception:
    print(f"Failure evidence retained: {work}", file=sys.stderr)
    raise
