# Recording Folder Dock user guide

Use this guide to install the dock, set up destinations and filenames, and understand what a folder switch does to a recording or replay.

[Plugin overview](../README.md) · [Installation, rollback and uninstall](INSTALLATION.md) · [Troubleshooting](TROUBLESHOOTING.md)

- [Install](#install)
- [Folders and presets](#folders-and-presets)
- [Recording and replay](#recording-and-replay)
- [Switch presets by game](#switch-presets-by-game)
- [Recording and replay filenames](#recording-and-replay-filenames)
- [Ignored applications](#ignored-applications)
- [Without a preset](#without-a-preset)
- [Appearance and updates](#appearance-and-updates)
- [Upgrading from v1.11.1](#upgrading-from-v1111)

## Install

You need **OBS Studio 33 or later**. Close OBS and [download the package for your platform](https://github.com/technicallyalex/recording-folder-dock/releases/latest).

For Flatpak, open a terminal in the download folder and replace `VERSION` in the command with the version in the filename, such as `1.14.0`.

| Platform | Package | Install |
| --- | --- | --- |
| Windows | `windows-x64.zip` | Extract, open Administrator PowerShell in that folder, run `.\install-windows.ps1`. |
| Native Linux | `linux-x86_64.tar.gz` | Extract, run `bash install-linux.sh`. |
| OBS Flatpak | `flatpak-x86_64.flatpak` | Run `flatpak install --user ./recording-folder-dock-VERSION-flatpak-x86_64.flatpak`. |

Open OBS and enable **Docks → Recording Folder**. Keep the module, `rfd-filesystem-helper` and `data` together; Windows/Linux installers preserve settings and a rollback backup.

The native package was tested on OBS 33.0.3 / Ubuntu 26.04. Other distributions can [build from source](DEVELOPMENT.md) or use Flatpak. OBS 31.1–32 users should keep [v1.4.0](https://github.com/technicallyalex/recording-folder-dock/releases/tag/v1.4.0).

[Portable installs, checksums, rollback and uninstall](INSTALLATION.md)

## Folders and presets

**Choose folder** changes the destination; **Open folder** opens it in your file manager. **Presets** selects a saved location. **Recents** lists the last ten successful destinations; clearing it does not delete files.

Open **Settings** below the preset dropdown. On the **Presets** tab, choose **New preset**, enter a name and folder, and optionally set a linked game and filename label. Each preset has separate recording and replay filename rules. **Delete preset** in its actions menu leaves the folder and recordings intact.

- Select a preset to edit it. **In use** marks the active recording folder. **Use [preset name] and close** activates the preset and closes Settings. With unsaved edits, **Save all & use [preset name]** saves changes from every tab first. Double-clicking also saves and activates the preset, but keeps Settings open.
- **Save changes** saves edits across all four tabs and keeps the manager open.
- **Close** appears when everything is saved. With unsaved edits, it changes to **Cancel**, which discards those edits; completed switches remain active.

The manager opens on the active preset when its destination is unique and remembers its size/list width. Presets sharing a folder do not identify a unique active preset.

![Preset manager with the active preset, recording and replay rules, and automatic game switching](../media/presets.png)

Saving a valid new/changed path creates missing folders. An active preset’s deleted folder is recreated in the background when its original drive is available. The indicator shows access confirmed, unavailable, or checking; it does not check free space. Destinations belong to the active OBS profile; presets, recents and preferences are shared. Existing media stays where it is.

## Recording and replay

![Recording behavior, ignored applications and dock appearance](../media/general.png)

Open **Settings → General** to choose what happens when you change folders or presets during a recording. Select **Save changes** to apply your choice.

| Choice | Result |
| --- | --- |
| **Keep recording in the current file** | OBS switches folders after you stop recording. |
| **Stop recording** | OBS saves the current file and switches folders. You start the next recording manually. |
| **Continue in a new file** | OBS saves the current file and automatically starts a new recording in the new folder. |

Idle switches never start recording. Keep queues the latest destination; choosing the current folder cancels it. Hover the path to inspect the pending folder. It is checked again after recording stops; profile/output changes cancel it.

**The plugin never starts or stops replay.** An active standard OBS replay buffer retains footage across folder changes. Future saves use the new folder and can contain footage from both sides of the switch; a save already in progress may use the previous destination.

New recordings sharing replay’s encoder can wait for its next keyframe. A shorter interval in OBS reduces that delay. Known folders are checked before stopping; cancellation or failure after a stop leaves recording stopped. See [troubleshooting](TROUBLESHOOTING.md) for recovery and empty short recordings.

Simple, Advanced Standard and Custom FFmpeg **Output to File** are supported. Unsupported live replay outputs must be stopped manually.

## Switch presets by game

On Windows or Linux:

1. Start the game and open **Settings**.
2. Select its preset and use **Link running game…**, or enter the actual executable filename in **Linked game (optional)**. Choose the game, not its launcher.
3. Turn on **Automatically Switch Folders by Game** above the preset list and select **Save changes**. The dock’s **Auto** button controls the same setting. Automatic filename detection works even when folder switching is off.

Auto matches presets by executable. For unlinked games, it uses the settings under **Without a preset**. The picker filters system processes and shows application icons where available. Unlinked presets can still be selected manually and use Auto filename rules.

Detection runs locally about every two seconds, without a game-title database. On Windows, Auto skips processes in the Windows directory, other sessions and shell components such as Windows Search. It prefers the foreground game; ambiguity or closing a game keeps the destination. Manual changes are respected until another game is selected or all linked games exit. Linux/Proton detection is best-effort. Flatpak uses OBS's existing host-command permission to detect games; the plugin does not change permissions.

## Recording and replay filenames

Each preset offers independent **Recording filename** and **Replay filename** choices:

| Choice | Result |
| --- | --- |
| **Use OBS filename** | Keep OBS naming, including replay prefix/suffix. The default. |
| **Add linked game name** | Add the filename label or the linked game’s name before the OBS filename. Requires an executable link. |
| **Add game name automatically** | Use the filename label first, then the linked game, then the detected game. If none is available, keep the OBS filename. |
| **Custom filename** | Set a pattern for this preset and output. |

Custom patterns support all **28 native OBS filename tokens**, plus `{game}`, `{preset}`, `{label}`, `{exe}`, `{counter}`, and `{obs_filename}`. **Insert token…** opens the searchable catalog. For example, `{game} - %CCYY-%MM-%DD %hh-%mm-%ss` produces `Battlefield 6 - 2026-12-15 21-34-08.mkv`. Use `{{` and `}}` for literal braces.

![Preset editor with independent recording and replay filenames](../media/filename-handling.png)

Custom patterns need no executable link; `{game}` uses the label, preset name, then executable stem. OBS controls extensions. Recording rules apply to the next recording; standard OBS 33+ replay rules resolve at save time without restarting the buffer. Existing media is not renamed. Counters are shared across outputs; previews do not consume them, but failed attempts can leave gaps.

### Ignored applications

Open **Settings → General** and select **Manage** beside **Ignored applications** to choose apps
that Auto must ignore. The first time you open it, select from your running apps.
Nothing is checked automatically. Choose **Use selection**, even if you want to ignore
none. Cancel leaves the list unchanged. Existing saved lists are kept.
Closing this first-use chooser brings you to the full Ignored applications panel,
where you can review the list, add apps by executable name, or remove entries.

Use **Add application…** to choose a running app with the same picker used for
**Link running game…**, or type its executable filename if it is not running. Entries match
the executable name, such as `chrome.exe`, rather than a folder path. Select entries
and choose **Remove selected** to allow those apps again. **Choose running applications…**
lets you check or uncheck several running apps at once; saved entries for apps that
aren't running stay in the list. Close the list, then use **Save changes** in the preset manager to
apply it; Cancel in the preset manager discards unsaved edits.

Ignored apps cannot automatically select a linked preset, create a game folder, or
supply a detected game name for recordings or replays. With no eligible game running,
Auto leaves the current folder unchanged and automatic filename rules keep OBS naming.
A real game can still be detected while an ignored app is open in the background.
You can manually select a preset to record an ignored app, such as a browser tutorial.
Existing files and folders are not renamed or moved.

### Without a preset

Open **Settings → Without a preset** to choose where Auto saves recordings for unlinked games and how OBS names recordings and replays outside preset folders.

Recording and replay each offer **Use OBS filename** (default), **Add detected game name**, or **Custom filename**. **Add detected game name** keeps the OBS filename if no game is detected. **Custom filename** uses the same token picker as presets.

With dock **Auto** enabled, a detected game without a linked preset uses the folder behavior below. Saving settings alone does not switch folders.

| Folder choice | Result |
| --- | --- |
| **Keep current folder** | Leave the destination unchanged. The default. |
| **Use OBS recording folder** | Use the profile’s remembered OBS directory, separate from plugin-selected paths. |
| **Custom path** | Use the configured folder; saving creates valid missing folders. |
| **Create a folder per game** | Choose a parent folder. When you start recording, Auto creates or reuses a subfolder named after the game executable, without `.exe`. Until then, saved replays go to the current folder. |

![A game folder and recording filename based on the same detected game](../media/without-preset.png)

The path field stays visible for every choice. It shows the current or OBS folder in grey when that path cannot be edited; Custom path and Create a folder per game each keep their own editable path.

Switching presets or choosing another folder follows the recording behavior in **General**. The replay buffer stays running. Preset filename rules take priority for their assigned folders.

Game folders are opt-in; **Keep current folder** remains the default. For example, parent `D:\Recordings` and detected `Game.exe` use `D:\Recordings\Game`. Choose another folder in the dock to override Auto for the current game, or turn Auto off to keep choosing folders manually. A different detected game, toggling Auto, or saving routing settings allows automatic selection again. Linked presets keep their own folders. Recording and replay filename choices remain independent.

On Linux, an unlinked Wine/Proton game or an executable in a Steam game folder can be recognized when it is the only candidate. Multiple candidates keep the current folder. Other native Linux games need a linked preset. Names come from executables, not a game-title database; use a preset when you want a specific folder name.

## Appearance and updates

Panels follow OBS’s appearance settings. In **Settings → General → Dock appearance**, choose **Compact** for icons with tooltips or **Full** for icons and labels. Select **Save changes**. Both retain the same hierarchy, adapt to dock width and remember your choice.

![Compact dock with the same control hierarchy and icon-only buttons](../media/dock-compact.png)

**Settings → About & Updates** shows the installed version, release notes and update controls. Select **Save changes** to keep your update preferences. Optional automatic checks contact GitHub at most daily; paths and game links are not sent. Windows/native Linux updates can close and reopen OBS after installing a verified package. Recording, streaming, replay and virtual camera must be stopped first. Flatpak updates use your software manager or Flatpak.

![About and Updates panel with version information and update checks](../media/about.png)

## Upgrading from v1.11.1

- Keep/Stop/Continue replaces the recording toggles. Replay still stays running during folder changes.
- Presets and explicit preferences are retained; recording and replay now have independent filename rules. New rules default to OBS naming.
- Older executable fallback migrates to Auto for both non-preset outputs. Review **Without a preset** if fallback was enabled.
- **Save changes** keeps Settings open. **Save all & use** also activates the selected preset and closes Settings. Install the complete package with OBS closed.

[Full v1.12.0 release notes](../.github/release-notes/v1.12.0.md)
