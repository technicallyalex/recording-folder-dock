# Recording Folder Dock

Choose where OBS records, right from a dock. Save presets and return to recent folders without opening Output Settings.

**OBS 33+ · Windows x64 · Linux x86-64 · OBS Flatpak**

[**Download latest release**](https://github.com/technicallyalex/recording-folder-dock/releases/latest) · [Report an issue](https://github.com/technicallyalex/recording-folder-dock/issues)

![Recording Folder Dock](media/dock.png)

## Install

Close OBS, download the package for your installation, then:

| Platform | Package | Install |
| --- | --- | --- |
| Windows | `windows-x64.zip` | Extract, open Administrator PowerShell in the extracted folder, run `.\install-windows.ps1`. |
| Native Linux | `linux-x86_64.tar.gz` | Extract, run `bash install-linux.sh` in the extracted folder. |
| OBS Flatpak | `flatpak-x86_64.flatpak` | Run `flatpak install --user ./recording-folder-dock-VERSION-flatpak-x86_64.flatpak`. |

Start OBS and enable **Docks → Recording Folder**. For OBS 31.1–32, keep [v1.4.0](https://github.com/technicallyalex/recording-folder-dock/releases/tag/v1.4.0). The native Linux binary targets Ubuntu 24.04 with the OBS Project PPA; other distributions can build from source or use OBS Flatpak.

[Portable installs, migration and uninstall](docs/INSTALLATION.md) · [Build from source](docs/DEVELOPMENT.md)

## Use the dock

- **Choose folder** selects the recording destination; **Open folder** opens it in your file manager.
- **Presets** selects a saved location. **+** opens the preset editor; enter full paths or use **Browse**. **Save** keeps all edits; **Save and use selected** also changes the recording destination. Saving new or changed paths creates missing folders.
- **Recents** lists the last ten successful destinations. **Clear recents** clears the list without deleting folders or recordings.
- **Auto-stop / restart replay** stops recording and replay before a folder change. Only replay restarts; recording stays stopped. Canceling the folder picker resumes replay on the unchanged destination. Enable Replay Buffer in OBS Output Settings first. The toggle remembers its state.

**Save replay footage before changing folders. Auto-stop discards unsaved replay footage.**

A checkmark means the folder reports read/write access; a cross means it is unavailable or restricted. A neutral indicator means the first check for this destination is still pending. Availability checks do not guarantee disk space or a successful recording. Actionable failures appear in a dismissible message; routine confirmations stay out of the dock.

The active preset's missing folder is recreated in the background when its original drive is available. Recovery can take longer after repeated failures. Folder changes belong to the active OBS profile; presets, recents and the toggle are shared. Existing recordings stay where they are. Simple, Advanced Standard and Custom FFmpeg **Output to File** are supported.

## Need help?

[Dock missing, replay not restarting or folder unavailable](docs/TROUBLESHOOTING.md) · [Installation and migration](docs/INSTALLATION.md) · [Development](docs/DEVELOPMENT.md)

Licensed under [GPL-2.0-or-later](LICENSE).

## AI disclosure

ChatGPT was used in development. The maintainer recorded this in [the original disclosure](https://github.com/technicallyalex/recording-folder-dock/commit/7da2a78a85f11a3479d6d6ccaa18795d8f10d582). That record does not identify models, affected files, specific tasks, or the proportion of AI-generated material, so those details remain unverified.

OpenAI Codex was used for the 2026-10-31 repository audit and to draft these disclosure and licensing documentation changes. This describes this audit only and does not establish earlier Codex use.

Codex also assisted the dock, icon, preset-editor and documentation update for the v1.5.0 development branch. This does not quantify earlier AI-assisted work.

## Licensing and third-party material

The project is [GPL-2.0-or-later](LICENSE), as stated in its source headers. The [third-party and distribution notes](docs/THIRD_PARTY_NOTICES.md) explain the OBS template provenance, OBS/Qt dependencies, screenshots, source availability, and remaining provenance limits. AI assistance does not change these terms or establish ownership of third-party material.
