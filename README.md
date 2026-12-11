<img src="media/logo.svg" width="112" alt="Recording Folder Dock logo">

# Recording Folder Dock

Choose your OBS recording folder from a dock. Save presets and return to recent folders without opening Output Settings.

**OBS 33+ · Windows x64 · Linux x86-64 · OBS Flatpak**

[**Download latest release**](https://github.com/technicallyalex/recording-folder-dock/releases/latest) · [Report an issue](https://github.com/technicallyalex/recording-folder-dock/issues)

![Recording Folder Dock](media/dock.png)

## Install

Download the package for your OBS installation and close OBS before installing.

| Platform | Package | Install |
| --- | --- | --- |
| Windows | `windows-x64.zip` | Extract, open Administrator PowerShell in the extracted folder, run `.\install-windows.ps1`. |
| Native Linux | `linux-x86_64.tar.gz` | Extract, run `bash install-linux.sh` in the extracted folder. |
| OBS Flatpak | `flatpak-x86_64.flatpak` | Run `flatpak install --user ./recording-folder-dock-VERSION-flatpak-x86_64.flatpak`. |

Start OBS and enable **Docks → Recording Folder**. For OBS 31.1–32, keep [v1.4.0](https://github.com/technicallyalex/recording-folder-dock/releases/tag/v1.4.0). The native Linux binary targets Ubuntu 24.04 with the OBS Project PPA; other distributions can build from source or use OBS Flatpak.

[Portable installs, migration and uninstall](docs/INSTALLATION.md) · [Build from source](docs/DEVELOPMENT.md)

## Use the dock

- **Choose folder** selects the recording destination; **Open folder** opens it in your file manager.
- **Presets** selects a saved location. **+** opens the preset manager. Select a preset in the left list, then edit its fields on the right. Use **Choose…** beside the folder field to browse. **Save** keeps all edits; **Save and use selected** also changes the recording destination. Saving new or changed paths creates missing folders. Switching presets keeps unsaved edits until Save or Cancel. The preset manager remembers its window size and list width between sessions.
- **Recents** lists the last ten successful destinations. **Clear recents** clears the list without deleting folders or recordings.
- **Auto-stop recording** stops an active recording before a folder or preset change, including game-driven changes. With it off, stop recording yourself before a manual change; game-driven changes wait. The toggle remembers its state.
- **Auto-resume recording** requires Auto-stop. It starts a new file in the new folder only when the plugin stopped an active recording for that change. It is off by default and remembers your choice. With it off, recording stays stopped. Switching while idle never starts recording. There is a brief gap between files; this is not seamless recording.

Known destinations are checked before auto-stop; a failed check leaves the current recording running. Canceling the folder picker, or a failure after recording has stopped, leaves it stopped. If resuming fails, the dock shows an error and does not retry automatically; check OBS and start recording manually.

The plugin never starts or stops the replay buffer. An active OBS replay buffer keeps running during folder changes and retains unsaved footage; an inactive buffer stays off. Future replay saves use the new folder. Canceling the picker leaves the destination unchanged. A save already being processed keeps its original destination. No extra encoding or replay-file moves are used. Unsupported replay outputs must be stopped manually.

A checkmark means the folder reports read/write access; a cross means it is unavailable or restricted. A neutral indicator means the folder check is pending. Failures appear in a dismissible message. The indicator does not guarantee free disk space or a successful recording.

The active preset's missing folder is recreated in the background when its original drive is available. Recovery can take longer after repeated failures. Folder changes belong to the active OBS profile; presets, recents and the toggles are shared. Existing recordings stay where they are. Simple, Advanced Standard and Custom FFmpeg **Output to File** are supported.

## Auto-switch preset by game

**One-time executable linking is required.** Preset names are only labels: a preset named “Evening clips” can be linked to `bf6.exe`. Automatic switching matches that executable, not the game or preset name. It does not guess a folder from similar names.

On native Windows/Linux OBS:

1. Start the game, open **+**, and add a preset with a name and full destination path (for example `D:\Game Capture\Battlefield 6`).
2. Select it in the left list and click **Link game…** beside **Linked game (optional)**, or enter the game's executable filename in **Linked game (optional)**. The picker shows application icons where available and filters system processes. Choose the game, not its launcher. If it is missing, type its executable filename directly. Leave this field blank for manual presets.
3. Save, then enable **Auto-switch preset by game** in the dock.

If no games are linked, the dock shows setup instructions. Leave the game executable blank for presets you only want to select manually.

Missing preset folders are created automatically. The mode remembers whether it is enabled. It waits for a stable match. With **Auto-stop recording** off, changes wait until recording stops. With it on, the current file finishes before the preset changes; **Auto-resume recording** can then start a new file in the new folder. An active replay buffer stays running and future saves use the selected preset folder, regardless of either recording toggle.

Windows prefers a linked foreground game. If only one linked game is running, it can select that preset even while OBS is in front. With multiple linked games and no clear foreground match, the current folder stays unchanged. Native Linux uses running executable names; multiple matches wait for ambiguity to clear. Closing a game keeps the last destination. A manual folder change is respected until another game is selected or all linked games have exited.

Detection polls locally about every two seconds. It saves only your chosen executable names, not a process inventory. It does not identify games from a database, launch games, or read game memory. Proton/Wine executable identification is best-effort. **Flatpak cannot inspect host games; automatic switching is unavailable there.** Manual presets remain supported.

## Recording filenames

Open **Presets (+) → Recording filename options…** to enable filename prefixes. Both options are off by default.

- **Add preset filename label** uses the active destination preset’s **Filename label**. This is separate from its display name. For example: `Battlefield 6_2026-12-10 20-43-12.mkv`.
- **Use executable name as fallback** applies when no preset label is available (or preset naming is off). On Windows it uses the foreground application’s executable name without `.exe`, for example `bf6_2026-12-10 20-43-12.mkv`. It does not identify games or translate executable names. Start the game before recording; the most recently observed application is retained while it runs. OBS and common desktop/launcher processes are excluded. On native Linux, fallback requires an unambiguous linked game; unlinked game detection is unavailable. Flatpak supports preset labels only.

With no available name, OBS’s original filename is used. The preview uses an example timestamp and extension; OBS retains its filename format, container and space-handling settings. Changes apply to the next recording, including split files; existing recordings and replay filenames are unchanged. Filename labels accept up to 80 characters and cannot contain path separators, reserved filename characters, trailing dots or OBS `%` formatting tokens. If multiple presets share the current destination, no preset label is chosen automatically.

## About & updates

The preset manager uses a left-hand preset list and a right-hand editor, with inline folder/game controls and a **Clear** action for game links. Global **Recording filename options…** remains separate from per-preset filename labels. The dock, preset manager and About panel use a consistent custom Qt interface. Choose **Follow OBS**, **Dark** or **Light** under **Appearance** in About & Updates. The choice is saved; Follow OBS uses the host's actual background, input, button, text and accent colors and refreshes when OBS changes theme. Recording and replay options use keyboard-accessible switches. Folder browsing still uses the platform's native dialog.

The dock follows OBS’s native font and compact spacing while retaining custom switches. Minimum width is 260 logical pixels; minimum height is at least 300 and grows with the content/font size, keeping the controls useful. Long destinations shorten visually with full-path tooltips. A circled green check confirms directory access (not free space).

Open **About & Updates** at the bottom of the dock for the installed version, release notes, repository, issue reporting and license. Automatic stable-release checks run at most once a day and can be disabled. They contact GitHub; no recording paths or game links are sent.

**Update and restart OBS** downloads the matching package and verifies its SHA-256 digest before requesting a normal OBS shutdown. Recording, streaming, replay, virtual camera and folder changes must finish first; the updater does not stop them. Windows may ask for administrator approval to install. The external helper preserves the previous installation and reopens OBS when enabled. Canceling OBS shutdown cancels installation after a three-minute wait. Native Linux requires `python3` (3.12+) and uses the per-user installer. Flatpak updates stay in the software manager/Flatpak workflow.

Development builds are not downgraded to an older published release. If a release has no matching package or GitHub digest, automatic installation is unavailable. Failed helper details remain in the update staging folder (`recording-folder-dock-updates` under OBS's local application data). Updates never publish a GitHub release.

## Need help?

[Dock missing or folder unavailable](docs/TROUBLESHOOTING.md) · [Installation and migration](docs/INSTALLATION.md) · [Development](docs/DEVELOPMENT.md)

Licensed under [GPL-2.0-or-later](LICENSE).

## AI disclosure

ChatGPT was used in development. The maintainer recorded this in [the original disclosure](https://github.com/technicallyalex/recording-folder-dock/commit/7da2a78a85f11a3479d6d6ccaa18795d8f10d582). That record does not identify models, affected files, specific tasks, or the proportion of AI-generated material, so those details remain unverified.

OpenAI Codex was used for the 2026-10-31 repository audit and to draft these disclosure and licensing documentation changes. This describes this audit only and does not establish earlier Codex use.

Codex also assisted the v1.5.0 interface update and v1.6.0 game-linked presets, update workflow and UI refinements. This does not quantify earlier AI-assisted work.

## Licensing and third-party material

The project is [GPL-2.0-or-later](LICENSE), as stated in its source headers. The [third-party and distribution notes](docs/THIRD_PARTY_NOTICES.md) explain the OBS template provenance, OBS/Qt dependencies, screenshots, source availability, and remaining provenance limits. AI assistance does not change these terms or establish ownership of third-party material.
