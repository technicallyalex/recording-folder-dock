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
| Windows | `windows-x64.zip` | Extract, open Administrator PowerShell in the extracted folder, run `.\install-windows.ps1`. |
| Native Linux | `linux-x86_64.tar.gz` | Extract, run `bash install-linux.sh`. |
| OBS Flatpak | `flatpak-x86_64.flatpak` | Run `flatpak install --user ./recording-folder-dock-VERSION-flatpak-x86_64.flatpak`. |

Open OBS and enable **Docks → Recording Folder**. On Windows and native Linux, keep the plugin, its `rfd-filesystem-helper` executable and `data` folder together; their installers keep a rollback backup and preserve settings.

The native Linux package requires OBS 33+ and was tested with OBS 33.0.3 on Ubuntu 26.04. Other distributions can [build from source](docs/DEVELOPMENT.md) or use OBS Flatpak. OBS 31.1–32 users should keep [v1.4.0](https://github.com/technicallyalex/recording-folder-dock/releases/tag/v1.4.0).

[Portable installs, migration and uninstall](docs/INSTALLATION.md)

## Folders and presets

**Choose folder** changes the recording destination; **Open folder** opens it in your file manager. **Presets** selects a saved location, and **Recents** lists the last ten successful destinations. Clearing recents does not delete files.

Open **+** for the unified preset manager. Choose **New preset**, enter a name and folder, and optionally set its linked game and filename label. Recording and replay filename rules belong to each preset. The actions menu includes **Delete preset**, which leaves its folder and recordings intact.

- The manager opens on the active preset when its destination is unique. Select another entry to edit it; an **In use** badge marks the actual active destination.
- Choose **Use [preset name] and close** beside Save changes and Cancel to save edits, activate the selection, and close the manager. Validation or switching errors keep it open. Double-click an entry to activate it while keeping the manager open.
- **Save changes** saves preset and non-preset filename edits together and keeps the manager open without activating a preset.
- **Cancel** discards unsaved edits. A completed folder switch remains active.

Activation follows the dock’s recording behavior and keeps a standard replay buffer running. Selecting a list entry edits it; use the activation button or double-click to make it active. Presets sharing the same folder do not identify a unique active preset.

Saving a new or changed path creates missing folders. The active preset's folder is also recreated in the background if it is deleted and its original drive is available. The editor remembers its size and list width.

![Preset manager with the active preset, recording and replay filename rules, and separate non-preset settings](media/presets.png)

The folder indicator shows a check for reported read/write access, a cross for an unavailable or restricted folder, and a neutral state while checking. It does not guarantee free space or a successful recording. Errors appear in a dismissible message.

Destinations belong to the active OBS profile; presets, recents and preferences are shared. Existing files stay where they are. Simple, Advanced Standard and Custom FFmpeg **Output to File** are supported.

## Recording and replay

Choose what happens when a folder or preset changes during a recording:

| Choice | Result |
| --- | --- |
| **Keep recording** | Keep writing to the original file. Switch to the chosen folder after recording stops. |
| **Stop recording** | Finish the current file, switch folders, and leave recording stopped. |
| **Continue in new folder** | Finish the current file, switch folders, and start a new recording there. |

These are exclusive choices. Switching while idle never starts a recording. Continuing creates a separate file; its first video frame depends on the encoder's next keyframe. OBS stays open.

In **Keep recording**, choosing another destination replaces the pending choice. Choosing the current folder cancels it. The displayed path stays on the current destination until the switch; hover it to see the pending folder. The destination is checked again when recording finishes. Profile/output changes cancel the pending switch.

Known destinations are checked before stopping; a failed check leaves the current recording running. Canceling a folder picker, or a failure after recording has stopped, leaves recording stopped. A failed resume shows an error without retrying automatically.

When replay already uses the encoder, a new recording can wait for its next keyframe. A shorter keyframe interval in OBS reduces that delay. See [troubleshooting](docs/TROUBLESHOOTING.md) if a very short recording contains no video.

**The plugin never starts or stops replay.** An active standard OBS replay buffer keeps its footage across folder changes; future saves use the new folder and can include footage from before and after the switch. An inactive buffer stays off. A save already in progress may use the previous destination. Unsupported live replay outputs must be stopped manually.

## Switch presets by game

On Windows or native Linux:

1. Start the game and open **+**.
2. Select its preset, then use **Link game…** or enter the game's executable filename in **Linked game (optional)**. Choose the game, not its launcher.
3. Save and enable **Auto** beside the dock’s preset button.

**Automatic preset switching requires an executable link.** Matching uses the executable, not the preset name. The picker filters system processes and shows application icons where available. If a game is missing, enter its executable filename manually. Unlinked presets can still be selected manually; their filename rules can independently use Auto naming.

Windows prefers a linked foreground game. Multiple ambiguous matches keep the current destination; closing a game also keeps the last destination. Manual folder changes are respected until another game is selected or all linked games exit. Detection runs locally about every two seconds; it does not identify games from a database. Proton/Wine identification is best-effort.

**Flatpak cannot inspect host games**, so game-based switching is unavailable there. Manual presets still work.

## Recording and replay filenames

Each preset has two independent sections: **Recording filename**, then **Replay filename**. Each offers:

| Choice | Result |
| --- | --- |
| **Use OBS filename** | Keep OBS's filename and replay prefix/suffix. This is the default. |
| **Add linked game name** | Add the preset's filename label, or its linked executable name without `.exe`, before the OBS filename. Link an executable in the preset first. |
| **Auto — add detected game name** | Add the filename label, linked executable, or recently detected game executable before the OBS filename. With no usable name, keep OBS naming. No executable link is required. |
| **Custom filename** | Set a pattern for this preset and this output only. |

Custom patterns support all **28 native OBS filename tokens**, plus `{game}`, `{preset}`, `{label}`, `{exe}`, `{counter}`, and `{obs_filename}`. **Insert token…** opens the searchable catalog. For example, `{game} - %CCYY-%MM-%DD %hh-%mm-%ss` produces `Battlefield 6 - 2026-12-15 21-34-08.mkv`. Use `{{` and `}}` for literal braces. Previews do not consume counter values.

![Preset editor with independent recording and replay filenames](media/filename-handling.png)

Custom patterns need no executable link. `{game}` uses the filename label, then preset name, then executable stem; the **Add linked game name** choice specifically uses the label or linked executable. OBS controls the output extension. New recording rules apply to the next recording; standard OBS 33+ replay rules resolve at save time without stopping the buffer. Existing media is not renamed. The persistent counter is shared across outputs and may have gaps after unsuccessful attempts.

### Without a preset

This separate section applies when the output folder is not assigned to a preset. It starts expanded, remembers its open/closed state, and resizes the manager to fit. Collapsing it does not disable its settings.

Recording and replay each offer **Use OBS filename** (default), **Auto game name**, or **Custom filename**. Auto keeps OBS naming when no game name is available. Custom uses the same tokens and picker as presets.

| Folder choice | Result |
| --- | --- |
| **Keep current folder** | Leave the active directory unchanged. This is the default. |
| **Use OBS recording folder** | Return to the profile’s remembered OBS directory, kept separate from plugin-selected paths. |
| **Custom path** | With dock Auto enabled, use this folder when a detected game has no linked preset. Saving creates valid missing folders. |

Folder changes follow Keep/Stop/Continue recording behavior and preserve replay buffering. Preset filename rules always take priority for their assigned folders.

## Appearance and updates

The dock and its panels follow OBS’s appearance settings. In **About & Updates → Dock display**, choose **Compact** for icons with tooltips or **Full** for labels and recording descriptions. Both keep the same control hierarchy, adapt to the dock width, and remember your choice.

![Compact dock with the same control hierarchy and icon-only buttons](media/dock-compact.png)

![About and Updates panel with version information, update checks](media/about.png)

**About & Updates** also shows the installed version and release notes. Optional automatic checks contact GitHub at most once a day; recording paths and game links are not sent. On Windows and native Linux, **Update and restart OBS** downloads a verified package and can close and reopen OBS. Recording, streaming, replay and virtual camera must be stopped first. Flatpak updates use Flatpak or your software manager.

## Upgrading from v1.11.1

- **Keep recording**, **Stop recording**, and **Continue in new folder** replace the recording toggles. Replay still stays running during folder changes.
- Recording and replay now have independent filename rules in each preset. Existing presets and explicit choices are retained.
- Older executable fallback migrates to Auto for both non-preset recordings and replays. Review **Without a preset** after upgrading if fallback was enabled.
- **Save changes** keeps the manager open; **Use [preset name] and close** activates the selection. Choose Full or Compact in About & Updates.
- Install the complete package with OBS closed. The plugin, filesystem helper, and data must stay together.

[Full v1.12.0 release notes](.github/release-notes/v1.12.0.md)

## Help and development

[Troubleshooting](docs/TROUBLESHOOTING.md) · [Installation](docs/INSTALLATION.md) · [Build and test](docs/DEVELOPMENT.md)

Licensed under [GPL-2.0-or-later](LICENSE). [Licensing, attribution and AI-assisted development disclosure](docs/THIRD_PARTY_NOTICES.md).
