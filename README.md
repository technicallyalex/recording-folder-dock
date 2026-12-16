<img src="media/logo.svg" width="112" alt="Recording Folder Dock logo">

# Recording Folder Dock

Manage where OBS records, switch presets by game, and automatically add the game’s name to recording filenames—all from a dock.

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

The native Linux binary targets Ubuntu 24.04 with the OBS PPA. Other distributions can [build from source](docs/DEVELOPMENT.md) or use OBS Flatpak. OBS 31.1–32 users should keep [v1.4.0](https://github.com/technicallyalex/recording-folder-dock/releases/tag/v1.4.0).

[Portable installs, migration and uninstall](docs/INSTALLATION.md)

## Folders and presets

**Choose folder** changes the recording destination; **Open folder** opens it in your file manager. **Presets** selects a saved location, and **Recents** lists the last ten successful destinations. Clearing recents does not delete files.

Open **+** for the unified preset manager. Choose **New preset**, enter a name and folder, and optionally set its linked game and filename label. Recording and replay filename rules belong to each preset. The actions menu includes **Delete preset**, which leaves its folder and recordings intact.

- The manager opens on the active preset when its destination is unique. Select another entry to edit it; an **In use** badge marks the actual active destination.
- Choose **Use [preset name] and close** beside Save changes and Cancel to save edits, activate the selection, and close the manager. Validation or switching errors keep it open. Double-click an entry to activate it while keeping the manager open.
- **Save changes** saves preset and non-preset filename edits together and keeps the manager open without activating a preset.
- **Cancel** discards unsaved edits. A completed folder switch remains active.

Activation follows the dock's recording stop/resume settings and keeps a standard replay buffer running. Duplicate destinations do not imply a unique active preset. The panel is modeless so you can activate a preset without closing it; other OBS dialogs still block folder changes.

Saving a new or changed path creates missing folders. The active preset's folder is also recreated in the background if it is deleted and its original drive is available. The editor remembers its size and list width.

![Preset manager with a preset list, folder and game fields, and recording filename options](media/presets.png)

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

Existing stop/resume preferences migrate to the matching choice.

Known destinations are checked before stopping; a failed check leaves the current recording running. Canceling a folder picker, or a failure after recording has stopped, leaves recording stopped. A failed resume shows an error without retrying automatically.

**The plugin never starts or stops replay.** An active standard OBS replay buffer keeps its footage across folder changes; future saves use the new folder and can include footage from before and after the switch. An inactive buffer stays off. A save already in progress may use the previous destination. Unsupported live replay outputs must be stopped manually.

## Switch presets by game

On Windows or native Linux:

1. Start the game and open **+**.
2. Select its preset, then use **Link game…** or enter the game's executable filename in **Linked game (optional)**. Choose the game, not its launcher.
3. Save and enable **Auto-switch preset by game** in the dock.

**Linking is required.** Matching uses the executable, not the preset name. The picker filters system processes and shows application icons where available. If a game is missing, enter its executable filename manually. Leave the field empty for manual-only presets.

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

**Without a preset** opens expanded and remembers whether you collapse it. It has a folder selector plus independent recording and replay choices: OBS filename (default), Auto game name, or Custom filename. These apply only when the output folder is not assigned to a preset. Auto uses a detected executable name and keeps OBS naming when none is available. Custom patterns support the same OBS tokens and token picker. **Keep current folder** (the default) leaves the active directory unchanged. **Use OBS recording folder** returns to the profile’s remembered OBS directory, kept separate from plugin-selected paths. **Custom path** is used by Auto when it detects a game without a linked preset; valid missing folders are created when saved. Folder changes follow the dock’s recording behavior and keep replay buffering running. Detection is local, not a game-title database; native Linux detection is limited and Flatpak cannot inspect host executables.

Custom patterns combine ordinary text, OBS's native filename tokens, and `{game}`, `{preset}`, `{label}`, `{exe}`, `{counter}`, or `{obs_filename}`. **Insert token…** offers the searchable catalog; Enter inserts the selected match. For example, `{game} - %CCYY-%MM-%DD %hh-%mm-%ss` produces `Battlefield 6 - 2026-12-15 21-34-08.mkv`. Use `{{` and `}}` for literal braces. Previews do not consume counter values.

![Preset editor with independent recording and replay filenames](media/filename-handling.png)

Custom patterns need no executable link. `{game}` uses the filename label, then preset name, then executable stem; the **Add linked game name** choice specifically uses the label or linked executable. OBS controls the output extension. New recording rules apply to the next recording; standard OBS 33+ replay rules resolve at save time without stopping the buffer. Existing media is not renamed. The persistent counter is shared across outputs and may have gaps after unsuccessful attempts.

Existing preset labels and fallback preferences migrate into the corresponding filename rules. If executable fallback was enabled, review both recording and replay naming in Without a preset after upgrading. New settings use OBS filenames for both outputs.

## Appearance and updates

The dock and its panels follow OBS’s appearance settings automatically. Open **About & Updates**, then choose **Dock display: Compact / Full**. **Compact** uses icons across the whole dock, with full names and explanations in tooltips. **Full** shows labels and recording descriptions without wrapping. Folder actions and recording choices stack when the dock is narrow. Both keep the same row hierarchy. The mode applies immediately and is remembered. Open **About & Updates** at the bottom of the dock to view the installed version and release notes, or check for updates. Controls adapt to the dock width and text size.

![Compact dock with the same control hierarchy and icon-only buttons](media/dock-compact.png)

![About and Updates panel with version information, update checks](media/about.png)

Optional automatic update checks contact GitHub at most once a day; recording paths and game links are not sent. On Windows and native Linux, **Update and restart OBS** downloads a verified package and can close and reopen OBS. Recording, streaming, replay and virtual camera must be stopped first; the updater does not stop them for you. Flatpak updates use Flatpak or your software manager.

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
