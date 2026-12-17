<img src="media/logo.svg" width="112" alt="Recording Folder Dock logo">

# Recording Folder Dock

Recording Folder Dock is an OBS Studio plugin that helps you organize recordings and replays as you capture them. Set the output folder right from the dock, save presets, and name captures after the preset or the game you're playing. It can even organize captures for games you haven't made presets for.

**Requires OBS 33+.** Packages are available for Windows x64, native Linux x86-64, and OBS Flatpak x86-64.

[**Download**](https://github.com/technicallyalex/recording-folder-dock/releases/latest) · [**User Guide**](docs/USER_GUIDE.md) · [Report an issue](https://github.com/technicallyalex/recording-folder-dock/issues)

![Recording Folder Dock with folder controls and presets](media/dock-overview.png)

## What it can do

- **Organizes recordings as you record.** Save presets with custom folders and filenames. Link presets to games and enable Auto to switch folders and naming rules when you switch games on supported desktop installations.
- **Names recordings and replays separately.** Give recordings and Replay Buffer saves their own naming rules. Both use the selected destination, and switching folders doesn't restart the standard OBS Replay Buffer.
- **Works without a preset.** Use the detected game name in filenames or set a custom pattern. For detected games without a linked preset, Auto can keep the current folder, return to the OBS recording folder, or use a custom folder. Flatpak can't detect host games, but manual presets still work.
- **Works with more than games.** Link a supported desktop app to a preset to keep app demos, tutorials, and other captures labeled and sorted.

![Preset manager with recording and replay filename settings](media/presets.png)

## Documentation

- [User Guide](docs/USER_GUIDE.md): presets, filenames, recording and replay workflows, appearance, and updates.
- [Installation and rollback](docs/INSTALLATION.md) · [Troubleshooting](docs/TROUBLESHOOTING.md) · [Release notes](https://github.com/technicallyalex/recording-folder-dock/releases) · [Build and test](docs/DEVELOPMENT.md)

Licensed under [GPL-2.0-or-later](LICENSE). See [licensing, attribution, and AI-assisted development disclosure](docs/THIRD_PARTY_NOTICES.md).
