# Recording handoff

Goal: user-requested stop-only or stop-and-resume when manual folder/preset or linked game changes. Existing Auto-stop recording retains its saved preference. New Auto-resume recording is off by default, depends on Auto-stop, and persists. Game switches may now stop a recording only when Auto-stop is enabled, superseding the previous unconditional deferral rule.

Use the existing asynchronous stop workflow. Resume only after a successful folder update and only when this operation requested stopping an active recording. Wait for native picker closure before starting. Guard destination, output mode and profile revision. Issue one start request, observe STARTED, and bound waiting; never retry blindly. User stops, new manual recordings, profile changes, shutdown, failed path changes, cancel and failed starts cancel the handoff. Same preset destination is a no-op. Existing picker behavior remains: Auto-stop stops before opening it; cancel leaves recording stopped. The replay buffer is never started/stopped.

- [x] Add regressions for handoff, stop-only, idle, user interference, profile change, failure, timeout, game changes and persistence.
- [x] Implement dependent recording control and guarded async handoff; update copy/docs.
- [x] Build versioned candidate, run native/visual checks, test in isolated OBS.
- [x] Install only if the user's OBS is closed, preserve previous builds, commit locally; no publishing.

## Verified

502 native checks pass. Compact dark/light renders reviewed. OBS 33.0.3 Advanced NVENC AV1 MKV, 720p30, three silent AAC tracks: actual manual preset selection finalized the old recording and started a new file in the new folder. Hidden linked-process tests (copied Windows ping binaries used only as synthetic executable identities) exercised two game handoffs with resume on, then a separate stop-only run. Resume run: three starts and two normal stops across before/after/before folders. Stop-only run: one start and one normal stop, no subsequent start. Each run had one replay start and zero replay stops before tester cleanup. Three normally finalized files fully decode and preserve all three tracks. The final sacrificial recording in the resume run was terminated during isolated test cleanup and excluded from media validation. Other original user processes were untouched; foreground UI automation stopped once the user's game became foreground.

Evidence: dist/live-handoff-qa/game-validation.json, media-validation.json, game-resume.log, game-stop-only.log. Native folder picker resume/cancel ordering, idle, failures, timeouts and user/profile interference are covered by native tests. Linux/Flatpak runtime and cross-drive output are not tested here.

