# About/update candidate validation

- Windows build succeeded; native suite: 272 checks, including stable-release parsing, platform/host/digest rejection, first-run/daily throttling and busy-OBS guard.
- Packaged Windows installer fixtures passed: modern layout, data, backup, repeat install, portable install, unrelated-file preservation and rejection guards.
- Linux helper archive tests passed for regular files, parent traversal, absolute paths, symbolic and hard links. Windows helper syntax parsed successfully.
- Reviewed production-widget dark and light captures, including 150% scaling. Corrected unreadable link defaults and native ampersand mnemonic handling. The dock retains its existing controls with a quiet logo/About footer.
- Installed final candidate while OBS was closed. Verified matching installed DLL and successfully loaded it against the installed OBS runtime dependencies. Backups are preserved.
- Read-only independent review caught first-run throttling and hidden-restart issues; both fixed. No further confirmed blocking issue found.

Limits: actual download → OBS shutdown → UAC installation → relaunch has not been exercised end to end. Native Linux/Flatpak builds and live platform integration still need CI/desktop validation before release. Flatpak delegates installation to its package system. Helpers preserve backups; automatic rollback after a partial installation failure is not implemented. Nothing was published as a release.
