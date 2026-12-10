# Preset list and inspector implementation

Approved concept C: native OBS dialog, quiet management actions, preset names at left and labeled fields at right. Folder browsing and game linking live beside their values; global filename settings remain outside the fields. No custom titlebar.

Implement a dialog-owned four-column QStandardItemModel shared with QListView. Inspector line edits update drafts immediately; switching rows loads under signal blockers. Persist only after all rows validate and atomic save succeeds. Cancel and close discard drafts, while preserving geometry and splitter state. Async pickers retain QPersistentModelIndex identity.

Files: new src/preset-inspector.hpp/.cpp; replace grid construction in folder-locations.cpp; migrate recording-filenames preview, test harness and screenshot fixtures. Keep existing folder/replay/game algorithms and settings schema compatible. Update README for list-and-editor workflow.

Verify: draft isolation and renaming; save while field focused; no-selection/empty/add/remove/50 limit; exact validation focus and no folder creation before validation; picker result identity after selection changes/removal; unsaved filename-label preview; cancel/close/save/use and geometry. Review real dark/light/long-path/minimum-size captures. Build a separate local 1.8.0 package; install only with OBS closed. No release requested.
