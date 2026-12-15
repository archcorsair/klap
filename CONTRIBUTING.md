# Contributing to Klap

Follow the [build instructions](README.md#build-and-run), then run the checks
from the repository root.

```sh
QT_QPA_PLATFORM=offscreen ./scripts/check.sh
```

This builds the app, runs QML lint and runs CTest. Tests use synthetic video
and disposable data. They do not record your desktop. The scripts share a
RelWithDebInfo build in `~/.cache/klap/build` by default. Set `KLAP_BUILD_DIR`
to use a different directory.

Capture, encoding and export live in `src/`, the interface in `qml/Klap/` and
the regression tests in `tests/`. Keep changes focused and add a regression
test for a bug fix where practical. Include the checks you ran in your pull
request.

For capture or desktop integration changes, test the installed app in Plasma
Wayland. Use a non-sensitive window, record a short clip, stop from the tray,
trim and save it. For clipboard changes, also paste into Dolphin after quitting.
Mention any desktop checks you could not run.

## Reporting bugs

[Open an issue](https://github.com/archcorsair/klap/issues) with steps to
reproduce, expected and actual behavior, distribution, Plasma and Qt versions.
For capture problems include the capture mode, screen resolution and scaling.
Review diagnostics for private paths, window titles and filenames before
posting. Use synthetic content for screenshots or example clips.
