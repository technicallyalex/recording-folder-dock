<img src="media/logo.svg" width="112" alt="Recording Folder Dock logo">

# Recording Folder Dock

Manage where OBS records, switch presets by game, and automatically add the game’s name to recording filenames—all from a dock.

**OBS 33+ · Windows x64 · Linux x86-64 · OBS Flatpak**

[**Download latest release**](https://github.com/technicallyalex/recording-folder-dock/releases/latest) · [Release notes](https://github.com/technicallyalex/recording-folder-dock/releases/tag/v1.11.1) · [Report an issue](https://github.com/technicallyalex/recording-folder-dock/issues)

![Recording Folder Dock with folder controls, presets and recording toggles](media/dock-overview.png)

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

Open **+** to manage presets. Select one in the left list, then edit its name, recording folder, optional linked game and optional filename label. Use **Choose…** to browse for a folder.

- **Save** keeps all preset edits without changing the destination.
- **Save and use selected** also switches to the selected preset's folder.
- **Cancel** discards unsaved preset edits. Moving between presets in the editor keeps those drafts until Save or Cancel.

Saving a new or changed path creates missing folders. The active preset's folder is also recreated in the background if it is deleted and its original drive is available. The editor remembers its size and list width.

![Preset manager with a preset list, folder and game fields, and recording filename options](media/presets.png)

The folder indicator shows a check for reported read/write access, a cross for an unavailable or restricted folder, and a neutral state while checking. It does not guarantee free space or a successful recording. Errors appear in a dismissible message.

Destinations belong to the active OBS profile; presets, recents and preferences are shared. Existing files stay where they are. Simple, Advanced Standard and Custom FFmpeg **Output to File** are supported.

## Recording and replay

The recording switches control what happens when a folder or preset changes, including a game-driven change:

| Auto-stop recording | Auto-resume recording | While recording |
| --- | --- | --- |
| Off | Unavailable | Stop recording yourself before a manual change; game changes wait. |
| On | Off | Finish the current file, switch folders and leave recording stopped. |
| On | On | Finish the current file, switch folders and start a new recording there. |

Auto-resume is off by default. It only restarts a recording that the plugin stopped for that change; switching while idle never starts recording. There is a brief gap between files.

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

## Name your recordings

In **+**, set a preset's **Filename label**, then open **Recording filename options…** beside that field. Both naming options are off by default.

| Option | Example filename |
| --- | --- |
| **Add preset filename label** | `Battlefield 6_2026-12-11 20-43-12.mkv` |
| **Use executable name as fallback** | `bf6_2026-12-11 20-43-12.mkv` |

The name is added **before** OBS's original filename. Preset labels take priority when enabled and available; fallback can also be enabled on its own. Without an available name, OBS uses its original filename.

On Windows, fallback uses the foreground application's executable name without `.exe`; start the game before recording. It does not look up a game's title. Native Linux requires an unambiguous linked game. Flatpak supports preset labels only.

OBS keeps its filename format, container and space-handling settings. Naming applies to the next recording, including split files. Existing files and replay filenames are unchanged.

## Appearance and updates

Open **About & Updates** at the bottom of the dock to choose **Follow OBS**, **Dark** or **Light**, view the installed version and release notes, or check for updates. Controls adapt to the dock width and text size.

![About and Updates panel with version information, update checks and appearance settings](media/about.png)

Optional automatic update checks contact GitHub at most once a day; recording paths and game links are not sent. On Windows and native Linux, **Update and restart OBS** downloads a verified package and can close and reopen OBS. Recording, streaming, replay and virtual camera must be stopped first; the updater does not stop them for you. Flatpak updates use Flatpak or your software manager.

## Upgrading from v1.6.0 or earlier

- **Auto-stop / restart replay has been removed.** Replay now stays running during folder changes. **Auto-stop recording** and **Auto-resume recording** control recordings only.
- The preset grid has been replaced by a preset list and editor. Folder, game and filename controls sit beside their fields.
- Filename labels are optional and separate from preset names. Enable naming explicitly; a preset name alone does not change filenames or link a game.
- Install the whole package, including the new filesystem helper. Existing presets and preferences are kept; review the recording toggles after upgrading.

[Full v1.11.1 release notes](https://github.com/technicallyalex/recording-folder-dock/releases/tag/v1.11.1)

## Help and development

[Troubleshooting](docs/TROUBLESHOOTING.md) · [Installation](docs/INSTALLATION.md) · [Build and test](docs/DEVELOPMENT.md)

Licensed under [GPL-2.0-or-later](LICENSE). [Licensing, attribution and AI-assisted development disclosure](docs/THIRD_PARTY_NOTICES.md).
