# Installation and migration

These packages require OBS 33 or newer. For OBS 31.1–32, keep [v1.4.0](https://github.com/technicallyalex/recording-folder-dock/releases/tag/v1.4.0). Close OBS before installing.

## Windows

Extract the Windows ZIP. Open PowerShell as Administrator, change to the extracted folder, then run:

```powershell
.\install-windows.ps1
```

The installer puts the DLL at `C:\ProgramData\obs-studio\plugins\recording-folder-dock\recording-folder-dock.dll`, beside `data` and `rfd-filesystem-helper.exe`. Keep the extracted plugin folder together; the helper is required for folder checks.

For a custom OBS installation:

```powershell
.\install-windows.ps1 -ObsPath "D:\OBS"
```

For portable OBS:

```powershell
.\install-windows.ps1 -Portable -ObsPath "D:\OBS"
```

Portable plugins belong under `<OBS root>\plugins\recording-folder-dock\`, with the same adjacent DLL/helper/data layout. Portable OBS does not use the ProgramData copy.

The installer backs up previous plugin files under `C:\ProgramData\obs-studio\plugin-backups\recording-folder-dock\` (portable: `<OBS root>\plugin-backups\recording-folder-dock\`) before removing this plugin's known legacy copies. Presets and OBS settings are not removed. Keep one plugin copy per OBS installation.

If cleanup reports an error, check the [troubleshooting guide](TROUBLESHOOTING.md). The new files may already be installed; verify them against the extracted package before retrying.

## Native Linux

Extract the native Linux archive and run `bash install-linux.sh` from the extracted folder. It installs the `.so` and required `rfd-filesystem-helper` beside `data` under `${XDG_DATA_HOME:-$HOME/.local/share}/obs-studio/plugins/recording-folder-dock/`.

The installer checks OBS version and linked dependencies, backs up the old per-user folder, and removes its known legacy module. Distribution-managed copies should be removed through their package manager. Backups are under the same `obs-studio/plugin-backups/recording-folder-dock/` data root.

The native package is built with Ubuntu 24.04 SDK dependencies and was runtime-tested on OBS 33.0.3 / Ubuntu 26.04. It still requires an installed OBS 33+; an older SDK used for compilation does not remove that requirement. Other distributions may need to [build from source](DEVELOPMENT.md).

## OBS Flatpak

Use the separate `.flatpak` package:

```sh
flatpak install --user ./recording-folder-dock-VERSION-flatpak-x86_64.flatpak
```

Replace `VERSION` with the downloaded version number. Folder access follows OBS's Flatpak permissions; use this extension package for Flatpak OBS.

## Checksums and rollback

Compare the downloaded package's SHA-256 with its entry in the release's `SHA256SUMS.txt`. Use `Get-FileHash <package> -Algorithm SHA256` in PowerShell or `sha256sum <package>` on Linux.

Windows and native Linux installers print their backup location. To roll back, close OBS and restore the complete previous plugin folder from that backup. Keep the module, helper and data together.

Presets and preferences are stored separately in OBS's `plugin_config/recording-folder-dock/settings.ini`. Back up that file before testing an older build; restoring binaries alone does not restore older settings.

## Uninstall

Close OBS and remove only the installed `recording-folder-dock` folder. This does not remove recordings. Flatpak users can run:

```sh
flatpak uninstall --user com.obsproject.Studio.Plugin.RecordingFolderDock
```

These locations follow [OBS's migration guide](https://obsproject.com/kb/legacy-plugin-developer-info) and the [OBS 33 Linux/Flatpak loaders](https://github.com/obsproject/obs-studio/tree/33.0.0/frontend/plugin-manager).

[Back to the README](../README.md) · [Troubleshooting](TROUBLESHOOTING.md)
