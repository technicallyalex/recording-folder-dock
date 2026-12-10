# About and updates implementation plan

Approved design: retain the compact dock controls, add a logo/About footer and a native dark-theme-compatible About dialog with version, release notes, update controls and three links. Use the approved SVG geometry, not the generated raster export.

- Add a focused About/update controller, Qt Network dependency and compiled-in version. Keep networking asynchronous, bounded and restricted to the project's GitHub releases. Check stable releases only; display prerelease development builds honestly.
- Add release parsing/version/asset tests, including malformed metadata, missing digest and incompatible packages. Only offer installation for a matching package with a SHA-256 digest.
- Download and verify before restart. Recheck output activity immediately before shutdown. Never stop recording, streaming or replay. Show actionable errors; require another click once outputs stop.
- Launch a bundled external helper before requesting normal OBS exit. Helper waits for this OBS process, backs up/installs using the existing installer, and reopens OBS. Windows elevation applies only to the installer. Linux uses python3 and the per-user installer. Flatpak routes installation through Flatpak instead of overwriting sandbox files.
- Update documentation, capture real widgets, run native checks, preserve a versioned install stage, commit. Install locally only while OBS is closed. Do not publish a release.

Validation: injected release metadata unit checks, existing destination suite, syntax checks for helpers, fixture screenshots for About and available-update states. Do not shut down the user's OBS as a QA shortcut; real restart/install integration remains an explicit test if OBS is in use.
