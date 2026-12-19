# Development

Build with CMake 3.28+, a C++17 compiler, OBS/libobs frontend development files, and Qt 6 Core, Widgets and Network. Package `rfd-filesystem-helper` beside the plugin and its `data` folder. The helper also uses Qt Gui on Windows for application icons.

Packages require **OBS 33+ at runtime** and use its plugin layout. Build SDKs are separate: Windows pins OBS 31.1.1 in [buildspec.json](../buildspec.json); native CI uses the OBS PPA's available SDK. Older SDK inputs do not make these packages suitable for older OBS installations.

## Build

### Windows

Install Visual Studio 2022 Build Tools with **Desktop development with C++**, a Windows SDK and CMake tools. The script downloads hash-pinned OBS/Qt dependencies:

```powershell
.\scripts\build-windows.ps1 -Test
```

### Native Linux

CI uses Ubuntu 24.04 with the OBS Project PPA configured:

```sh
sudo apt install cmake ninja-build g++ pkg-config python3 obs-studio qt6-base-dev libsimde-dev
bash scripts/build-linux.sh
```

The PPA supplies its development files; do not mix it with Ubuntu's separate `libobs-dev`. Other distributions need matching OBS/Qt development packages. Check the installed OBS version before a live test: a build SDK may be older than the required runtime. v1.12 was runtime-tested on OBS 33.0.3 / Ubuntu 26.04.

Headless builders need `xvfb` and `xauth`. Use `xvfb-run -a bash scripts/build-linux.sh`: the replay formatter test initializes libobs and needs a display even with Qt's minimal platform.

### Flatpak

Install Flatpak, flatpak-builder, Python 3 and Git. Commit source/build changes first; the script archives one resolved `HEAD` and rejects uncommitted build inputs:

```sh
bash scripts/build-flatpak.sh
```

It uses the installed OBS Flatpak's matching SDK and defaults to stable. Headless builders need `xvfb`, `xauth` and the `xvfb-run -a` prefix. The generated manifest grants X11/shared IPC access only during tests.

For retained inputs, set `RFD_FLATPAK_OBS_REF` to a full application ref and optionally set `RFD_FLATPAK_OBS_COMMIT`, `RFD_FLATPAK_RUNTIME_COMMIT` and `RFD_FLATPAK_SDK_COMMIT`. The remote must still supply those commits. The extension branch follows OBS; its manifest pins the resolved OBS application and SDK commits. The recorded runtime commit is evidence, not an independent runtime lock.

Scripts write versioned packages to `dist/` and refuse existing package outputs. Preserve previous candidates under distinct names before rebuilding the same version. Builds do not install into OBS.

## Checks and screenshots

```sh
python -m pip install clang-format==19.1.5
python scripts/check-format.py
python -m unittest discover -s tests -p 'test_*.py'
```

The formatter accepts `--fix` and checks first-party C/C++ under `src`, `tests` and `scripts`, excluding dependencies and Lookout.

Build scripts run six native suites: game detection, filename templates, atomic settings, localization, filesystem probes and dock behavior. They use real Qt widgets/libobs configuration with controlled frontend callbacks. Windows installer fixtures cover migration, portable/repeat installs and rejection guards. Linux fixtures use temporary XDG paths and mocked dependencies. Flatpak checks installed module/helper/locale paths before bundling.

Run `scripts/build-windows.ps1 -Test -Screenshots` for sample-data widget captures in `media/`; OBS settings are untouched. Options include `RFD_SCREENSHOT_LIGHT=1`, `QT_SCALE_FACTOR=1.5` or `2`, `RFD_CAPTURE_WIDTH=250`, and `RFD_CAPTURE_FONT_SIZE=15`. Review the PNGs: a fixture theme is not proof of live OBS appearance.

Before release, check picker cancellation, real output destinations, folder recovery, shutdown, keyboard focus, long paths, narrow docks, large fonts and OBS themes. Distinguish mocked tests from live footage, accessibility-tool, Wayland and hardware-encoder coverage. Replay-active recording tests must allow for the next keyframe, wait for media beyond codec headers, and decode finalized files.

## Runtime contracts

- **Folder safety.** Probes, recovery, preflight and Windows icon decoding run in a helper with a four-second deadline. Failed routine probes back off to at most one per 32 seconds. Persisted volume identity prevents recreating folders on the wrong drive. Missing unbound legacy presets require explicit selection; Choose folder can rebind a moved destination.
- **Recording handoffs.** `recordingBehavior` stores Keep/Stop/Continue as 0/1/2, with compatibility flags. Keep's transient queue is latest-wins and drains after finalization with fresh preflight/profile/output checks. A profile change, new recording or deletion of its preset prevents a stale switch. Continue starts only after this operation stopped recording and successfully changed folders. Replay is never started or stopped.
- **Detection.** A worker scans at most every two seconds and requires stable observations. Windows prefers foreground executables; Linux reads `/proc`, including best-effort Wine/Proton identification. For games without links, it accepts a unique Wine/Proton executable or a process under a Steam game installation, excluding known launchers and crash helpers; ambiguous candidates retain the destination. Only the current user's processes can be unlinked game candidates. Ambiguity retains the destination. Picker filtering excludes system helpers without restricting background matching. Flatpak uses `flatpak-spawn --host` with OBS's existing `org.freedesktop.Flatpak` permission. A fixed read-only script collects only the host user's processes; Wine command lines are read only to identify the executable. Scans have a 1.5-second deadline and 1 MiB output limit. Missing helpers, denied access, truncated output and command failures return an unsupported snapshot without changing the destination. No permission overrides are added. Only configured executable names persist; scans/icons are transient. See [game-detection.cpp](../src/game-detection.cpp).
- **Filename rules.** `filenameConfig` schema 2 stores stable IDs and independent `obs`, `game`, `auto`, `custom` rules for each output. `patternForContext` resolves labels, links and fresh detection. Metadata is escaped literally; OBS expands its 28 native tokens. Recording temporarily supplies the format during `RECORDING_STARTING`, restoring it with ownership checks. Replay's synchronous `saving` hook uses a mutex-protected snapshot, never QWidget/frontend configuration from the encoder thread. Collision checks protect replay names; atomic counters are shared across outputs and may have gaps. See [recording-filenames.cpp](../src/recording-filenames.cpp) and [replay-filenames.cpp](../src/replay-filenames.cpp).
- **Without a preset.** Rules apply only outside preset folders. Folder sources are current/OBS/custom/game. Game mode has a separate absolute parent path; each detected executable becomes one sanitized direct child, with Windows device names escaped and no path traversal. Parent volume bindings protect against recreating folders on an unavailable/replaced drive. Manual folder choices hold for the current game; turning Auto off disables routing. Remembered OBS bases and last plugin-written paths are separate maps keyed by profile/output; plugin switches never replace the base. First adoption cannot infer a historical pre-plugin path. Auto routes stable unlinked matches through the same safeguards; Current makes no folder change.
- **Migration.** Legacy templates/inheritance flatten into independent custom rules; disabled naming stays OBS naming. Executable fallback maps to Auto for both unmatched outputs. Folder mode revision 2 separates current from OBS; older `obs` values migrate to current to preserve behavior. `filenameMode` and `presetOnlyFilenames` are compatibility state, not another global override system.
- **Editor and display.** Preset/unmatched drafts save atomically. Save changes stays open; Use [preset name] and close and double-click share validation/activation, with double-click staying open. `unmatchedExpanded` saves independently of drafts; collapse does not disable rules. Content-derived minimum sizes refit after layout/font changes, bounded by the work area. `dockCompact` applies across the dock and follows OBS's palette; there is no separate theme setting.

Tests inject a monotonic clock for handoff deadlines. Most widget tests use synchronous probes; separate integration checks cover the background helper. Live detection and encoded-media continuity need separate evidence.

## Release

1. Set the reviewed version in `buildspec.json`. Write `.github/release-notes/vX.Y.Z.md` relative to the previous published release.
2. Review and merge the candidate. Preserve prior packages, tags and assets.
3. Push `vX.Y.Z` **only when ready to publish**. The [workflow](../.github/workflows/release.yml) validates the tag, builds/tests platforms, stages three separate packages/checksums, and publishes automatically. It refuses existing releases; failed publication may leave a draft.

Stage without publishing using `python scripts/prepare-release.py <artifact-directory> <new-output-directory>`.

Source tags identify code, not byte-identical builds. Native `BUILD-INFO.txt` records packages, tools, OBS/Qt and shared libraries. Flatpak sidecars record refs/commits and the generated manifest. Windows archives are hash-pinned, but compiler/SDK inputs still matter. These are not full distribution snapshot locks.

Installation paths follow the [OBS migration guide](https://obsproject.com/kb/legacy-plugin-developer-info) and [Linux/Flatpak loaders](https://github.com/obsproject/obs-studio/tree/33.0.0/frontend/plugin-manager). Native system installs use `lib/obs-modules/plugins` and `share/obs/obs-modules/plugins`; Flatpak extensions use the same relative paths, merged beneath `/app/plugins` by OBS. Per-user native installs use `$XDG_DATA_HOME/obs-studio/plugins/<name>/<name>.so` with adjacent `data`.

Based on the [OBS plugin template](https://github.com/obsproject/obs-plugintemplate). Licensed under [GPL-2.0-or-later](../LICENSE).

[README](../README.md) · [Installation](INSTALLATION.md) · [Localization](../data/locale/README.md)
