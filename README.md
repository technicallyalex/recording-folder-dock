<img src="media/logo.svg" width="112" alt="Recording Folder Dock logo">

# Recording Folder Dock

Manage recording folders, switch presets by game, and customize recording and replay filenames—all from an OBS dock. Automatically add a game’s name or create your own filename pattern.

**OBS 33+ · Windows x64 · Linux x86-64 · OBS Flatpak**

[**Download latest release**](https://github.com/technicallyalex/recording-folder-dock/releases/latest) · [Release notes](.github/release-notes/v1.12.0.md) · [Report an issue](https://github.com/technicallyalex/recording-folder-dock/issues)

![Recording Folder Dock with folder controls, presets and recording choices](media/dock-overview.png)

## Install

Close OBS, then download the package for your installation.

| Platform | Package | Install |
| --- | --- | --- |
| Windows | `windows-x64.zip` | Extract, open Administrator PowerShell in that folder, run `.\install-windows.ps1`. |
| Native Linux | `linux-x86_64.tar.gz` | Extract, run `bash install-linux.sh`. |
| OBS Flatpak | `flatpak-x86_64.flatpak` | Run `flatpak install --user ./recording-folder-dock-VERSION-flatpak-x86_64.flatpak`. |

Open OBS and enable **Docks → Recording Folder**. Keep the module, `rfd-filesystem-helper` and `data` together; Windows/Linux installers preserve settings and a rollback backup.

The native package was tested on OBS 33.0.3 / Ubuntu 26.04. Other distributions can [build from source](docs/DEVELOPMENT.md) or use Flatpak. OBS 31.1–32 users should keep [v1.4.0](https://github.com/technicallyalex/recording-folder-dock/releases/tag/v1.4.0).

[Portable installs, checksums, rollback and uninstall](docs/INSTALLATION.md)

## Folders and presets

**Choose folder** changes the destination; **Open folder** opens it in your file manager. **Presets** selects a saved location. **Recents** lists the last ten successful destinations; clearing it does not delete files.

Open **+** to manage presets. Choose **New preset**, enter a name and folder, and optionally set a linked game and filename label. Each preset has separate recording and replay filename rules. **Delete preset** in its actions menu leaves the folder and recordings intact.

- Select an entry to edit it; **In use** marks the confirmed active destination. **Use [preset name] and close** saves, activates and closes after success. Double-click activates while keeping the manager open.
- **Save changes** saves all preset/non-preset drafts without activating or closing.
- **Cancel** discards unsaved edits; completed switches remain active.

The manager opens on the active preset when its destination is unique and remembers its size/list width. Presets sharing a folder do not identify a unique active preset.

![Preset manager with the active preset, recording and replay rules, and separate non-preset settings](media/presets.png)

Saving a valid new/changed path creates missing folders. An active preset’s deleted folder is recreated in the background when its original drive is available. The indicator shows access confirmed, unavailable, or checking; it does not check free space. Destinations belong to the active OBS profile; presets, recents and preferences are shared. Existing media stays where it is.

## Recording and replay

Choose what happens when a folder or preset changes during recording:

| Choice | Result |
| --- | --- |
| **Keep recording** | Continue in the original file; switch after recording stops. |
| **Stop recording** | Finish the file, switch folders, and stay stopped. |
| **Continue in new folder** | Finish the file, switch folders, and start a new recording. |

Idle switches never start recording. Keep queues the latest destination; choosing the current folder cancels it. Hover the path to inspect the pending folder. It is checked again after recording stops; profile/output changes cancel it.

**The plugin never starts or stops replay.** An active standard OBS replay buffer retains footage across folder changes. Future saves use the new folder and can contain footage from both sides of the switch; a save already in progress may use the previous destination.

New recordings sharing replay’s encoder can wait for its next keyframe. A shorter interval in OBS reduces that delay. Known folders are checked before stopping; cancellation or failure after a stop leaves recording stopped. See [troubleshooting](docs/TROUBLESHOOTING.md) for recovery and empty short recordings.

Simple, Advanced Standard and Custom FFmpeg **Output to File** are supported. Unsupported live replay outputs must be stopped manually.

## Switch presets by game

On Windows or native Linux:

1. Start the game and open **+**.
2. Select its preset and use **Link game…**, or enter the actual executable filename in **Linked game (optional)**. Choose the game, not its launcher.
3. Save and enable **Auto** beside the dock’s preset button.

Automatic switching requires an executable link; preset names do not determine matching. The picker filters system processes and shows application icons where available. Unlinked presets can still be selected manually and use Auto filename rules.

Detection runs locally about every two seconds, without a game-title database. Windows prefers the foreground game; ambiguity or closing a game keeps the destination. Manual changes are respected until another game is selected or all linked games exit. Native Linux/Proton detection is best-effort. **Flatpak cannot inspect host games**; manual presets still work.

## Recording and replay filenames

Each preset offers independent **Recording filename** and **Replay filename** choices:

| Choice | Result |
| --- | --- |
| **Use OBS filename** | Keep OBS naming, including replay prefix/suffix. The default. |
| **Add linked game name** | Add the filename label or linked executable stem before OBS’s filename. Requires an executable link. |
| **Auto — add detected game name** | Use the label, linked executable or recent detected executable, in that order. No usable name means OBS naming. No link is required. |
| **Custom filename** | Set a pattern for this preset and output. |

Custom patterns support all **28 native OBS filename tokens**, plus `{game}`, `{preset}`, `{label}`, `{exe}`, `{counter}`, and `{obs_filename}`. **Insert token…** opens the searchable catalog. For example, `{game} - %CCYY-%MM-%DD %hh-%mm-%ss` produces `Battlefield 6 - 2026-12-15 21-34-08.mkv`. Use `{{` and `}}` for literal braces.

![Preset editor with independent recording and replay filenames](media/filename-handling.png)

Custom patterns need no executable link; `{game}` uses the label, preset name, then executable stem. OBS controls extensions. Recording rules apply to the next recording; standard OBS 33+ replay rules resolve at save time without restarting the buffer. Existing media is not renamed. Counters are shared across outputs; previews do not consume them, but failed attempts can leave gaps.

### Without a preset

This separate section applies outside preset folders. It starts expanded, remembers its state and resizes the manager to fit. Collapsing does not disable its settings.

Recording and replay each offer **Use OBS filename** (default), **Auto game name**, or **Custom filename**. Custom uses the same tokens/picker; Auto keeps OBS naming when no name is available.

With dock **Auto** enabled, a detected game without a linked preset uses the folder behavior below. Saving settings alone does not switch folders.

| Folder choice | Result |
| --- | --- |
| **Keep current folder** | Leave the destination unchanged. The default. |
| **Use OBS recording folder** | Use the profile’s remembered OBS directory, separate from plugin-selected paths. |
| **Custom path** | Use the configured folder; saving creates valid missing folders. |

Folder changes follow Keep/Stop/Continue and preserve replay. Preset filename rules take priority for their assigned folders.

## Appearance and updates

Panels follow OBS’s appearance settings. In **About & Updates → Dock display**, choose **Compact** for icons with tooltips or **Full** for labels/descriptions. Both retain the same hierarchy, adapt to dock width and remember your choice.

![Compact dock with the same control hierarchy and icon-only buttons](media/dock-compact.png)

**About & Updates** shows the version, release notes and update controls. Optional automatic checks contact GitHub at most daily; paths and game links are not sent. Windows/native Linux updates can close and reopen OBS after installing a verified package. Recording, streaming, replay and virtual camera must be stopped first. Flatpak updates use your software manager or Flatpak.

![About and Updates panel with version information and update checks](media/about.png)

## Upgrading from v1.11.1

- Keep/Stop/Continue replaces the recording toggles. Replay still stays running during folder changes.
- Presets and explicit preferences are retained; recording and replay now have independent filename rules. New rules default to OBS naming.
- Older executable fallback migrates to Auto for both non-preset outputs. Review **Without a preset** if fallback was enabled.
- Save changes stays open; Use [preset name] and close activates. Install the complete package with OBS closed.

[Full v1.12.0 release notes](.github/release-notes/v1.12.0.md)

## Help and development

[Troubleshooting](docs/TROUBLESHOOTING.md) · [Installation](docs/INSTALLATION.md) · [Build and test](docs/DEVELOPMENT.md)

Licensed under [GPL-2.0-or-later](LICENSE). [Licensing, attribution and AI-assisted development disclosure](docs/THIRD_PARTY_NOTICES.md).
