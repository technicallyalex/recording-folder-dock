# Troubleshooting

## Installation and folder access

| Symptom | What to do |
| --- | --- |
| Dock is missing | Confirm OBS 33+, the correct package and **Docks → Recording Folder**. Restart after installing; check OBS's log and the [installation paths](INSTALLATION.md). |
| Missing filesystem helper | Close OBS and reinstall the complete package, including `rfd-filesystem-helper` and `data`. The DLL or `.so` alone is insufficient. |
| Folder shows a cross | Check the original drive, full path, write permissions and Flatpak access. Reconnect the drive, edit the preset or choose another folder. A checkmark reports access, not free space or guaranteed recording success. |
| Folder shows a neutral indicator | Its access check is pending. Slow filesystems take longer; repeated failures back off to at most one routine check per 32 seconds. |
| Deleted preset folder is not recreated | Allow the next background check and confirm the original drive is present. A missing unbound legacy preset may require selecting once. Choose folder can rebind a moved destination. |
| Flatpak cannot access a folder | Grant OBS access to that destination in your Flatpak permission settings, then retry. |
| Installer retains an old `.pdb` | Debug symbols are not a loadable plugin. Verify the new DLL, helper and data against the package; keep the backup. Other cleanup errors can occur after new files are installed—inspect the reported path before retrying from Administrator PowerShell. |

## Presets and game detection

**Selecting a preset edits it.** Select **Use [preset name] and close** to activate it. With pending edits, **Save all & use [preset name]** saves changes on every tab before activating. Double-clicking also saves and activates the preset but leaves Settings open. **Save changes** saves without activating or closing. **Close** changes to **Cancel** while edits are pending; Cancel discards those drafts, not completed switches. **In use** marks the confirmed destination.

If a preset cannot be saved, correct its highlighted field: use a unique name and an absolute path, or browse with **Choose…**. Saving a valid new/changed path creates missing folders.

If automatic switching does not work:

1. Turn on **Auto** below the preset dropdown, next to **Settings**.
2. Link the actual game executable. Matching uses the executable, not the preset name or launcher; enter the filename manually if the picker omits it.
3. Close folder pickers and finish any replay startup/shutdown. In **Settings → General**, **Keep recording in the current file** waits until you stop recording. **Stop recording** and **Continue in a new file** switch folders immediately.

Ambiguous matches keep the current folder. Linux and Flatpak can identify a unique Wine/Proton executable or a process under a Steam game installation. Other games may need an executable link. Flatpak uses OBS's existing host-command permission; if that permission is denied or the helper is unavailable, use manual presets.

For an unlinked game, **Without a preset → Folder** controls automatic routing: Keep current folder, Use OBS recording folder, Custom path, or Create a folder per game. The last option needs a parent folder; each detected executable gets a subfolder there. Save the settings and enable dock Auto. Choosing another folder manually holds it for the current game. Its filename rules apply only outside preset folders.

## Recording and replay

- **Recording did not resume:** open **Settings → General**, select **Continue in a new file**, then select **Save changes**. It resumes only when this operation stopped an active recording and successfully changed folders. Idle changes, cancellation and failed switches do not start recording. Check the error and OBS log; failed starts are not retried automatically.
- **A very short recording is empty with replay active:** OBS can wait for the encoder's next keyframe. Try a longer clip or a shorter keyframe interval in OBS's encoder settings. This also occurs with native filenames and the plugin disabled.
- **Folder appears unchanged in Keep recording:** the active file stays in its original folder. Hover the path to inspect the pending destination; the latest selection replaces it. Choosing the current folder cancels it, and profile/output changes discard it.
- **Replay saved to the previous folder:** a save already in progress may use its previous destination. Future saves use the new folder. Unsupported live replay outputs must be stopped manually; the plugin never starts or stops replay.

Known destinations are checked before stopping recording. Failed preflight leaves it running. Canceling a picker or failing after a stop leaves recording stopped.

## Filenames and appearance

Check **Recording filename** or **Replay filename** in the active preset. **Use OBS filename** keeps OBS naming. **Add linked game name** requires a linked executable. **Add game name automatically** uses the filename label first, then the linked game, then the detected game. Custom patterns can use `{game}` or `{label}`. See the [filename reference](USER_GUIDE.md#recording-and-replay-filenames).

Outside preset folders, open **Settings → Without a preset** and choose **Add detected game name** for recordings or replays. Windows can detect a foreground application. Linux and Flatpak need a single matching game process. If no game is detected, this option keeps the OBS filename. The dock’s **Auto** button controls folder switching only. Filename detection works even when it’s off.

To restore button labels, choose **Settings → General → Dock appearance → Full**, then **Save changes**. Compact uses icons with tooltips across the dock. Both follow OBS's appearance settings.

## Report an issue

Include plugin/OBS versions, operating system, package type, reproduction steps and relevant `[recording-folder-dock]` log entries. Remove personal paths or other private details from shared logs/screenshots.

[Report an issue](https://github.com/technicallyalex/recording-folder-dock/issues) · [README](../README.md) · [Installation](INSTALLATION.md)
