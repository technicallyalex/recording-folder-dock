# Troubleshooting

| Symptom | Check | What to do |
| --- | --- | --- |
| Game preset does not switch | Auto-switch preset by game enabled; saved executable matches the actual game; recording/replay state | Link the game instead of its launcher. The picker filters system/background entries; if a game is missing, enter its executable filename in the table. Stop recording or enable Auto-stop recording. Standard OBS replay buffering does not block switching; wait for any replay startup/shutdown to finish. Multiple running matches hold the current folder. |
| Automatic folder switching is disabled in Flatpak | OBS is sandboxed | Use native Windows/Linux OBS for detection. Manual presets and folder selection still work in Flatpak. |
| Dock is missing | OBS version, architecture and package type; **Docks → Recording Folder** | Restart OBS after installation. Check OBS's log for a plugin load error and confirm the [installation location](INSTALLATION.md). |
| Recording does not resume | Auto-stop and Auto-resume enabled; recording was active before switching; OBS output errors | Resuming creates a new file after the old one finishes. Idle recordings, canceled/failed changes and recordings already stopping are not started. A failed start is not retried automatically; check OBS and start manually. |
| Folder shows a cross | Drive connected, permissions, full path and OBS sandbox access | Reconnect the original drive, edit the preset, or choose another folder. A checkmark is a lightweight access indication, not a disk-space or recording guarantee. |
| Folder shows a neutral indicator | The first check for this destination is pending | Allow the check to finish. A slow filesystem can delay it; repeated failures back off to at most one routine check per 32 seconds. |
| A preset cannot be saved | Highlighted cell and specific error in the editor | Use a unique name and a full path, or Browse to an existing folder. New or changed paths create missing folders when saved. |
| A deleted preset folder is not recreated immediately | Original drive available and preset drive binding established | Background recovery waits for the next check. A missing legacy preset may need selecting once to confirm its drive. Use Choose folder to explicitly rebind a moved destination. |
| Flatpak cannot access a folder | OBS's sandbox permissions | Grant OBS access to the specific destination through your Flatpak permission settings, then retry. Do not grant unrelated filesystem access. |
| Installer reports access denied on an old `.pdb` | Whether the new DLL and `data` were installed and whether a legacy DLL remains | The debug-symbol file is not a loadable plugin. Check the new files against the extracted package. Retry cleanup from Administrator PowerShell if needed; preserve the backup. |

Use **Dismiss** to hide a failure message. A different problem or another failed folder-change attempt can show a new message. Successful actions do not add status text. Preset editor **Save** saves all edits without changing the destination. **Save and use selected** saves all edits and applies the selected preset; any invalid preset must be fixed first. Validation selects that preset and focuses the relevant field.

Folder changes preserve an active standard OBS replay buffer. Future saves use the new folder; a save already in progress can still use the previous folder. Canceling leaves the destination unchanged. The dock refuses unsupported live replay outputs instead of stopping them. Manually stopping replay in OBS still discards unsaved footage. The plugin never starts or stops replay. **Auto-stop recording** stops recordings before manual or game-driven folder changes. **Auto-resume recording** starts a new file afterward only if the plugin stopped that recording. With resume off, or after canceling/failed folder selection, recording stays stopped.

For a report, include plugin and OBS versions, operating system, package type, steps to reproduce and the relevant `[recording-folder-dock]` log entries. Review logs and screenshots for personal folder names or other private details before sharing. [Report an issue](https://github.com/technicallyalex/recording-folder-dock/issues).

[Back to the README](../README.md) · [Installation and migration](INSTALLATION.md)
