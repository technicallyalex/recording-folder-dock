# Uninterrupted replay folder switching

Goal: change the destination of OBS standard replay output without stopping it or clearing encoded packets.

User approved the live directory update approach. Keep existing recording-stop consent and inactive replay start behavior. Reject unsupported replay outputs and transitions. Validate the folder and save the profile before applying a directory-only patch to the referenced replay output. Cancel leaves it unchanged. A replay save already in progress retains its original destination; future saves use the new directory. No extra encoding, temporary replay saves, or file moves.

- [x] Add native tests using frontend/output stubs and real OBS settings data for live directory changes, cancel, failure, and game switching.
- [x] Replace replay stop dependency with capability/transition checks; retain bounded inactive-start retry.
- [x] Update wording and docs; version candidate separately.
- [x] Build, run checks, package and install only if OBS is closed. Live encoded-footage continuity must be separately verified.

## Live QA still required before release

Use a populated standard replay buffer with a visible before/after marker. Switch destinations, save, and inspect the clip for both markers and every enabled audio track. Repeat Simple/Advanced modes, AV1, cross-drive switching, an already-running replay save, cancel, and failed/inaccessible destinations. Confirm no Replay Buffer stopped/started events for a live switch. The native test suite verifies settings and calls, not encoded-footage continuity. No public release is authorized by this implementation request.


## Recording-only control, v1.9.1
User clarified that replay must keep its on/off state unconditionally. Removed all replay startup/retry code and simplified the persisted switch to Auto-stop recording. This supersedes the earlier inactive replay startup behavior. 419 native checks pass; compact dark/light renders reviewed. Installed with OBS closed and verified package hashes. Live encoded-footage continuity still needs verification.
