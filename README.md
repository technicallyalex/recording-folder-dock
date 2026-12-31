<img src="media/logo.svg" width="112" alt="Recording Folder Dock logo">

# Recording Folder Dock

Recording Folder Dock is an OBS Studio plugin that helps you organize recordings and replays as you capture them. Set the output folder right from the dock, save presets, and name captures after the preset or the game you're playing. It can even organize captures for games you haven't made presets for.

**Requires OBS 33+.** Packages are available for Windows x64, native Linux x86-64, and OBS Flatpak x86-64.

[**Download stable**](https://github.com/technicallyalex/recording-folder-dock/releases/latest) · [**User guide**](docs/USER_GUIDE.md) · [Report an issue](https://github.com/technicallyalex/recording-folder-dock/issues)

![Recording Folder Dock with folder controls and presets](media/dock-overview.png)

## What it can do with recordings and replays

- **Organizes recordings as you record.** Save presets with custom folders and filenames. Link presets to games and enable Auto to switch folders and naming rules when you switch games.
- **Names recordings and replays separately.** Give recordings and Replay Buffer saves their own naming rules. Both use the selected destination, and switching folders doesn't restart the standard OBS Replay Buffer.
- **Works without a preset.** Use the detected game name in filenames or set a custom pattern. Choose a parent folder and Auto creates a subfolder for each game when you start recording. You can still keep the current folder, return to the OBS recording folder, or use a custom folder.
- **Keeps unwanted apps out of Auto.** Choose which apps to ignore so they don't select recording folders or supply game names for recordings and replays.
- **Works with more than games.** Link an app to a preset to keep demos, tutorials, and other recordings labeled and sorted.

![Preset manager with recording and replay filename settings](media/presets.png)

## Documentation

- [User guide](docs/USER_GUIDE.md): presets, filenames, recording and replay workflows, appearance, and updates.
- [Installation and rollback](docs/INSTALLATION.md) · [Troubleshooting](docs/TROUBLESHOOTING.md) · [Release notes](https://github.com/technicallyalex/recording-folder-dock/releases) · [Build and test](docs/DEVELOPMENT.md)

Licensed under [GPL-2.0-or-later](LICENSE). See [licensing, attribution, and AI-assisted development disclosure](docs/THIRD_PARTY_NOTICES.md).
