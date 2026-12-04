# Installation and migration

Use the package for your OBS installation. These packages require OBS 33 or newer; OBS 31.1–32 users should keep [v1.4.0](https://github.com/technicallyalex/recording-folder-dock/releases/tag/v1.4.0). Close OBS before installing.

## Windows

Extract the Windows ZIP. Open an Administrator PowerShell in the extracted folder and run:

```powershell
.\install-windows.ps1
```

The installed DLL belongs at `C:\ProgramData\obs-studio\plugins\recording-folder-dock\recording-folder-dock.dll`, beside `data`.

For a custom OBS installation:

```powershell
.\install-windows.ps1 -ObsPath "D:\OBS"
```

For portable OBS:

```powershell
.\install-windows.ps1 -Portable -ObsPath "D:\OBS"
```

Portable plugins belong under `<OBS root>\plugins\recording-folder-dock\`, with the same adjacent DLL/data layout. Portable OBS does not use the ProgramData copy.

The installer backs up previous plugin files under `C:\ProgramData\obs-studio\plugin-backups\recording-folder-dock\` (portable: `<OBS root>\plugin-backups\recording-folder-dock\`) before removing this plugin's known legacy copies. Presets and OBS settings are not removed. Install into one discovery location for the OBS instance you use.

If a cleanup error appears, see [troubleshooting](TROUBLESHOOTING.md). An error does not necessarily mean the copy failed; verify the installed files before retrying.

## Native Linux

Extract the native Linux archive and run `bash install-linux.sh` from the extracted folder. It installs the `.so` beside `data` under `${XDG_DATA_HOME:-$HOME/.local/share}/obs-studio/plugins/recording-folder-dock/`.

The installer checks OBS version and linked dependencies, backs up the old per-user folder, and removes its old module. Distribution-managed system copies should be removed through their package manager. Backups are under the same `obs-studio/plugin-backups/recording-folder-dock/` data root. The binary targets Ubuntu 24.04 with the OBS PPA; other distributions may need to [build from source](DEVELOPMENT.md).

## OBS Flatpak

Use the separate `.flatpak` package:

```sh
flatpak install --user ./recording-folder-dock-VERSION-flatpak-x86_64.flatpak
```

Use the actual downloaded filename. Folder access follows OBS's Flatpak permissions. The native Linux archive is not the Flatpak extension package.

## Uninstall

Close OBS and remove only the installed `recording-folder-dock` folder. This does not remove recordings. Flatpak users can run:

```sh
flatpak uninstall --user com.obsproject.Studio.Plugin.RecordingFolderDock
```

These locations follow [OBS's migration guide](https://obsproject.com/kb/legacy-plugin-developer-info) and the [OBS 33 Linux/Flatpak loaders](https://github.com/obsproject/obs-studio/tree/33.0.0/frontend/plugin-manager).
