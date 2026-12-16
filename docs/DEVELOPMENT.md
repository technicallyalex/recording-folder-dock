# Development

Builds require CMake 3.28+, a C++17 compiler, OBS frontend development files, and Qt 6 Widgets. The adjacent `rfd-filesystem-helper` executable uses Qt Core (plus Qt Gui for Windows application icons) and must be packaged with the module. The Windows script downloads pinned OBS and Qt dependencies automatically.

Packages use OBS 33's plugin layout. Windows builds with the pinned SDK; native Linux uses the OBS PPA's available development files. No new frontend API is required, but the installation layout requires OBS 33+. Use v1.4.0 with OBS 31.1–32.

## Windows

Install Visual Studio 2022 Build Tools with **Desktop development with C++**, a Windows SDK, and CMake tools.

```powershell
.\scripts\build-windows.ps1 -Test
```

## Linux

On Ubuntu 24.04 with the OBS Project PPA configured:

```sh
sudo apt install cmake ninja-build g++ pkg-config python3 obs-studio qt6-base-dev libsimde-dev
bash scripts/build-linux.sh
```

For other distributions, install their OBS and Qt development packages. The OBS PPA includes its own headers; do not mix it with Ubuntu's separate `libobs-dev` package.

On a headless builder, install `xvfb` and `xauth`, then run `xvfb-run -a bash scripts/build-linux.sh`. The replay formatter tests initialize libobs, which requires a display even when Qt uses its minimal platform.

## Flatpak

Install Flatpak, flatpak-builder, Python 3, and Git. Commit source changes before building; the script archives one resolved `HEAD` revision and uses the OBS Flatpak's matching SDK. It rejects uncommitted source/build inputs so the package version and archived source agree. The default OBS branch is stable.

```sh
bash scripts/build-flatpak.sh
```

On a headless builder, install `xvfb` and `xauth` and prefix that command with `xvfb-run -a`. The generated manifest grants X11 and shared IPC access only during tests; it does not change installed extension permissions.

Flatpak staging uses a unique versioned working directory on every run; source archives never overlay old files. Build metadata records the resolved OBS application, runtime and SDK refs and OSTree commits, plus SDK compiler and build-tool versions. Set `RFD_FLATPAK_OBS_REF` (full application ref), `RFD_FLATPAK_OBS_COMMIT`, `RFD_FLATPAK_RUNTIME_COMMIT`, and `RFD_FLATPAK_SDK_COMMIT` to request retained historical inputs (the extension branch follows the selected OBS branch); the remote must still supply those commits. The generated manifest pins the resolved OBS application and SDK commits. The recorded runtime commit describes the installed runtime; it is not an independent manifest runtime lock because the extension builds against OBS.

Packages are written to `dist/`. Each version has its own output; scripts refuse to overwrite an existing package. Builds do not install the plugin into OBS.

## Formatting

Install the pinned formatter with `python -m pip install clang-format==19.1.5`, then run `python scripts/check-format.py`. Add `--fix` to format in place. The CI gate uses the same version and OBS `.clang-format`; it checks only first-party C/C++ files beneath `src`, `tests` and `scripts`, excluding dependencies and Lookout.

## Tests and manual checks

CI builds and tests Windows, Ubuntu 24.04 with the OBS PPA, and the OBS Flatpak runtime. Tests use real Qt widgets and OBS configuration I/O with controlled frontend callbacks. They cover output-mode selection, recording stop/resume sequencing and preservation of replay state, profile changes, failed-save recovery, preferences, preset folder creation, history, and folder availability.

Before releasing, check the plugin inside OBS: dock layout and restart, native folder selection/cancellation, actual recording and replay destinations, unavailable folders, and clean shutdown. Linux desktop checks include X11/Wayland and Flatpak folder permissions. Automated checks do not establish compatibility with every Linux distribution.

## Interface verification

The dock uses one project-authored outline icon family in `src/dock-icons.hpp`. Icons inherit the application palette; availability also uses shape and accessible text. Full mode keeps labels/descriptions visible without wrapping. Compact paints icons while retaining accessible names/tooltips and the same row hierarchy. Recording behavior uses three exclusive choices; a static mechanical-switch glyph identifies automatic game preset selection. Failure messages can be dismissed; they are not routine success notifications.

The native suite checks notice visibility/dismissal, initial pending availability, and field-specific preset validation. These checks do not establish screen-reader announcement quality. Before release, verify keyboard focus, screen-reader error announcements, narrow docks, long paths, 100/150/200% DPI, light/dark/high-contrast OBS themes, and the native Windows/Linux folder pickers. Preset validation must focus the first invalid field without saving partial edits.

## Game detection

Windows enumerates executable names with Tool Help and prioritizes the foreground PID. Native Linux reads executable names from `/proc`; Wine/Proton argv[0] can identify `.exe` names. Flatpak host detection is deliberately disabled rather than escaping the sandbox. Process lists and icon paths are transient; only explicitly configured executable names are persisted. The picker scan runs off the UI thread. Windows picker candidates need visible, titled, non-tool windows and exclude Windows-directory executables and system helpers. Native Linux filters other users and common system helpers; hidden games can be linked by filename. Picker filtering does not restrict background matching. Windows application icons load through the bounded helper; Linux uses the platform theme, with a neutral controller fallback. Folder action buttons use short labels in narrow docks while keeping their full accessible names.

A private worker scans at most once every two seconds when enabled. A stable match is required before selection. Matching is exact (case-insensitive on Windows). Ambiguous matches do not choose arbitrarily. The normal preset path/volume/write checks are reused. Keep recording waits until recording finishes; manual destinations are queued, and automatic game selections wait for an idle recording state. Stop recording ends the active file before switching. Continue in new folder starts a new file only if this change stopped an active recording and the switch succeeded; idle changes never start recording. Canceling a folder picker after stopping leaves recording stopped. Replay remains running during folder changes, preserving unsaved footage; future replays save to the new folder without a replay restart. Game mappings and the opt-in setting are saved atomically with existing preferences. Tests inject process snapshots and a clock; real game/Proton/foreground behavior still needs desktop QA.

## Recording and replay filenames

`filenameMode` values 1/2 remain compatibility flags for no unmatched override / some unmatched override; runtime uses independent rules in `filenameConfig.unmatched`. 0 is retained for legacy decoding. `presetOnlyFilenames` marks the migration. `filenameConfig` schema 2 retains stable IDs and independent recording/replay rules (`obs`, `game`, `auto`, `custom`). Legacy schema 1 assigned templates and global references flatten into each preset's custom pattern; unused library/global state is cleared. Legacy disabled naming migrates to OBS rules. The atomic transaction commits preset metadata and both per-preset and unmatched rules together.

`filename-templates` retains all 28 native OBS tokens and plugin substitutions. Metadata compiles as literal text; OBS handles native time/video expansion. An active destination resolves its own rules without any global override. Linked-game rules require an executable and use its stem when no label is supplied. Without-a-preset rules apply only when no preset folder matches. The scanner runs for automatic game switching, Auto filename rules or unmatched custom patterns referencing game/exe identity.

Recording formats are supplied temporarily during RECORDING_STARTING and restored with ownership checks. Standard OBS 33+ replay outputs expose a synchronous `saving` signal immediately before generating a filename. `ReplayFilenames` uses that signal with a mutex-protected value snapshot; it never accesses QWidget/frontend config from the encoder thread and never starts or stops replay. It preserves OBS's original replay format and checks collisions before supplying a basename. Counter values are atomic, shared across outputs, and persisted by the UI; previews do not consume them. Counters may have gaps after failed output attempts, and OBS still controls extensions.

`FilenameWorkspace` edits per-output rules and independent Without a preset rules in the same atomic draft. There is no separate template manager or global-rule selector. The footer Use [name] and close action and double-click share validation/recording-consent logic. The footer action closes after successful activation or accepted deferred selection; failures remain visible. Double-click keeps the editor open. In use is based on the confirmed saved preset ID, so editing a draft path does not move the badge.

Native regression suites cover template/token validation, serialization, UI transactions, preset activation, output handoffs and a real libobs saving signal with mocked output settings. These tests do not prove encoded-footage continuity or all output/container combinations; live OBS and native Linux/Flatpak QA must be reported separately.

## Reliability checks

Folder probes, recovery and destination validation run in an adjacent helper process with a four-second deadline. All destinations use bounded polling; failed probes back off to at most one check every 32 seconds. The helper isolates potentially blocked native filesystem calls from the OBS process; shutdown must not wait indefinitely for a stalled filesystem probe.

Preset volume identity is stored in the settings file. Linux uses a filesystem UUID when available, otherwise the device and mount root. Legacy presets acquire this binding when observed on an available folder. A missing unbound preset must be explicitly selected once; automatic recovery will not guess which drive it belongs to. Use Choose folder to explicitly rebind a moved destination.

Recording stop/resume deadlines use an injected monotonic clock in tests. The UI tests run synchronous folder probes except for a separate background-probe integration check. Timing tests advance the clock instead of sleeping through production timeouts. OBS's log records recovery failures and recording stop/resume failures. Folder changes do not stop or restart replay.

## Screenshots

Run `scripts/build-windows.ps1 -Test -Screenshots` to capture the real plugin widgets with sample data in a standalone Qt harness. Captures include the compact dock, failure message and preset-validation state. PNGs are written to `media/`; OBS settings are untouched. The harness uses a demonstration theme; OBS supplies the production theme. Set `RFD_SCREENSHOT_LIGHT=1` for light fixtures or `QT_SCALE_FACTOR=1.5` / `2` for scaling checks. Set `RFD_CAPTURE_WIDTH=250` to exercise the narrowest supported dock. Set `RFD_CAPTURE_FONT_SIZE=15` for larger-text fixtures; preset captures cover the list/inspector layout, long paths and field validation.

## Release

Use the exact release tag to recover a published package's source. A source tag alone does not reproduce its binary: host tools, native packages and stable Flatpak refs can change. Native `BUILD-INFO.txt` records the installed package inventory, compiler/build-tool versions, OBS/Qt versions and shared libraries; Flatpak sidecar artifacts record resolved refs/commits and the generated manifest. These are build evidence, not a complete distribution snapshot lock or a guarantee of byte-identical output. Windows dependency archives are hash-pinned, but its compiler and Windows SDK environment also affect output. Bump `buildspec.json` in the reviewed main history, merge, then push the matching `vX.Y.Z` tag. Before tagging, write reviewed notes in `.github/release-notes/vX.Y.Z.md`, comparing changes with the previous published release. Do not replace published tags or assets. The Release workflow validates the version, runs platform builds and release-tool tests, and publishes the three separate packages with SHA-256 checksums. Existing release assets are never replaced. If publication fails, a draft may remain for inspection.

Run `python -m unittest discover -s tests -p 'test_*.py'` to test release staging locally.

The packaged Windows installer test also covers migration backups, portable installs, repeat installs, and version guards in isolated folders. Linux installer fixtures run on Linux with temporary XDG paths and mocked OBS/dependency commands. Flatpak builds check the installed module, filesystem helper and locale paths before bundling.

OBS 33 paths were checked against the [migration guide](https://obsproject.com/kb/legacy-plugin-developer-info) and the [platform loader implementations](https://github.com/obsproject/obs-studio/tree/33.0.0/frontend/plugin-manager). Native system installs use `lib/obs-modules/plugins` and `share/obs/obs-modules/plugins`; Flatpak extensions use `lib/obs-modules/plugins` and `share/obs-modules/plugins`. Native per-user installs use `$XDG_DATA_HOME/obs-studio/plugins/<name>/<name>.so` with adjacent `data`. Do not use the old general Plugins Guide's folder structure for these packages.

Based on the [OBS plugin template](https://github.com/obsproject/obs-plugintemplate). Licensed under [GPL-2.0-or-later](../LICENSE).

[Back to the README](../README.md) · [Installation](INSTALLATION.md)

## Dock display and recording choices

`recordingBehavior` stores Keep/Stop/Continue as 0/1/2. Legacy autoStop/autoResumeRecording values migrate to the corresponding choice; compatibility flags are written for rollback. `dockCompact` is a global preference. It is selected in About & Updates and saved atomically before applying to the dock. A failed save restores the previous selection.

Full minimum width uses the stacked layout at the current font size. Folder actions and recording choices independently switch between rows and stacks as available width changes. Compact equalizes the preset/Auto/+ row and keeps icon targets at least 30 logical pixels high, increasing for larger fonts. Icons use the inherited OBS palette. No independent theme preference is introduced.

Keep recording defers a selected manual destination without changing the active file. Its queue is transient, latest selection wins, and profile/output identity is checked at application time. It drains only after recording is fully stopped, using fresh folder preflight. Starting a new recording before the queued callback prevents a mid-file change. Removing the referenced preset cancels an associated queued creation request. Replay controls remain untouched.

Save changes commits the preset draft and refreshes its baseline without closing the manager. Use [name] and close remains the explicit activation-and-close action. Both new preset output rules default to `obs`; existing rules are retained. The `auto` rule is opt-in per output. Shared `patternForContext` resolves label/link/fresh-detected-executable consistently for preview, recording and replay; absent identity preserves the original OBS filename. Auto rules enable the bounded game scan even with preset auto-switch and unmatched fallback disabled. Detection updates the replay adapter without stopping it.

`filenameConfig.unmatched` stores independent recording/replay rules and current/OBS/custom folder source plus path. Old fallback on migrates to Auto for both outputs; off to OBS. Save preflights new custom fallback folders through the bounded helper, creates valid missing directories and persists their drive binding. Automatic routing requires the dock Auto control, stable unlinked-game detection and a custom path; Current source leaves the directory unchanged. OBS source restores the remembered profile directory. Foreground unlinked games take the fallback path even with a linked game running in the background. Ambiguous background matches retain the current directory. Folder creation/recovery and recording switching share the preset safeguards; replay is never stopped.

Folder mode revision 2 separates current from OBS. Old `obs` folder-source values migrate to current, preserving their former no-change behavior. OBS base paths and last plugin-applied paths are stored separately by profile path and output section/key. Refresh captures external OBS changes; successful plugin writes mark their own path before refreshing, so preset switches do not replace the base. Both maps are saved atomically with preferences and survive restarts. On first adoption, the currently configured OBS directory becomes the base; historical pre-plugin directories cannot be inferred.

`unmatchedExpanded` is an independent boolean UI preference, default true. The disclosure never enters filename snapshots or their dirty state. `PresetInspector::contentMinimumWidth/Height` calculate natural form and surrounding-panel dimensions; `PresetWindowSizer` uses these for initial/minimum window geometry and refits after source, selection, font or splitter changes. Disclosure resize retains a baseline across bounded queued layout passes so delayed Qt invalidations do not swallow the size change. Screen bounds remain enforced; overflow is retained as a last resort if the entire form cannot physically fit the display.
