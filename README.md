# Klap

Klap records short, silent screen clips on **KDE Plasma Wayland**. Pick a window,
a screen, or a region, then trim the clip and copy it to the clipboard or save
an H.264 MP4. The workflow is inspired by [Kap](https://github.com/wulkano/Kap).

Klap is in early development. It uses KWin's KDE-specific screencast protocol
and PipeWire. Other compositors and X11 are unsupported. Full-screen 4K
recordings can fall below 30 FPS. Audio recording is currently unavailable.

## Install on Arch Linux or CachyOS

On an up-to-date x86-64 system, download the `.pkg.tar.zst` file and
`SHA256SUMS` from the same [GitHub release](https://github.com/archcorsair/klap/releases).
In a directory containing just those two files, run

```sh
sha256sum --check --ignore-missing SHA256SUMS &&
  sudo pacman -U ./klap-*-x86_64.pkg.tar.zst
```

Open **Klap** from the Plasma application menu. The package installs
`/usr/bin/klap`. A previous installation under `~/.local` can take precedence
in the launcher. Check the system installation with
`/usr/bin/klap --check-capture-support` in your Plasma session.

For updates, install the newer package the same way. To build the package
yourself, install `base-devel`, download and review the release's `PKGBUILD`,
then run `makepkg -si` as your regular user in its directory. The recipe
downloads and verifies the corresponding source archive.

## Build and run

On Arch Linux or CachyOS with Plasma Wayland, install the build and test dependencies.

```sh
sudo pacman -Syu --needed base-devel git cmake ninja python qt6-base qt6-declarative \
  qt6-multimedia-ffmpeg kpipewire kwayland layer-shell-qt wayland ffmpeg
git clone https://github.com/archcorsair/klap.git
cd klap
./scripts/run.sh
```

The script builds and installs Klap under `~/.local` and launches it. After
that, open **Klap** from the application menu. To install without starting
the app, run `./scripts/install-local.sh`. Both commands update any existing
local installation.

KWin checks that the running executable matches the installed desktop entry.
Launching the binary from the build directory can prevent capture. To check
authorization without starting a recording, run
`~/.local/bin/klap --check-capture-support` in your Plasma session.

For other distributions, you need a C++20 compiler, CMake 3.21+, Ninja,
pkg-config, Wayland development tools, Qt 6.11+ (Quick, Quick Controls 2,
Multimedia, Widgets, Network, Wayland Client), KPipeWire, KWayland and
LayerShellQt 6.7+, and FFmpeg with libx264. Install the development files for
libavcodec, libavformat, libavutil and libswscale, plus the `ffmpeg` and
`ffprobe` commands. Tests also require Python 3 and Qt Test.

## Record and export

1. Choose **New recording**. Drag a region, or select **Window** or **Screen**
   and click the target. Press **Enter** to record or **Esc** to cancel.
2. Click **Stop** beside the recording area or use **Stop recording** in the
   tray menu. If you resize a captured window, the video keeps its initial size.
3. Drag the timeline handles to trim the clip. Use the settings button below
   the preview to change quality, target file size, resolution, FPS or destination.
4. Press **Ctrl+C** to export to the clipboard or **Ctrl+S** to save a file.
   Press **?** for all editor shortcuts.

With a system tray, closing the editor leaves Klap running. Choose **Edit
recording** to reopen the current clip or **Quit Klap** to exit.

## Where recordings go

- **Originals are temporary.** Klap removes the scratch recording when you
  replace it or quit. After a crash, the next launch cleans up unfinished
  captures in `~/.cache/klap/klap/captures`.
- **Clipboard exports persist after you quit.** Klap copies a file reference.
  The MP4 stays in `~/.local/share/klap/klap/clipboard` until you delete it.
  Clearing clipboard history leaves that file on disk.

These are the default paths. Klap follows the XDG cache and data settings.

See [Contributing](CONTRIBUTING.md) for local checks and bug reports.

## License

Copyright © 2026 archcorsair and Klap contributors.

Klap is free software licensed under the [GNU General Public License](LICENSE),
version 3 or any later version (GPL-3.0-or-later). It comes without warranty.

The [KDE screencast protocol](protocols/README.md) retains its upstream
copyright and [LGPL-2.1-or-later license](LICENSES/LGPL-2.1-or-later.txt).
