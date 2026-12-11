# Quality audit fixes

Scope: fix technical findings from dist/quality-audit-2026-12-11/REPORT.md, build a versioned local candidate, install only while OBS is closed. No publication.

1. Preserve all shared settings keys during atomic dock saves; test live cache and failed commits.
2. Isolate slow directory checks in a cancellable helper process; validate before stopping recordings; test timeout and cancellation.
3. Wire OBS catalogs to scoped Qt translations with English fallback and expanded-text tests.
4. Correct outdated behavior documentation and metadata; record Linux/Flatpak dependency evidence and clean staging.
5. Enforce pinned formatting, build 1.11.0, run regression and installer tests, review integration.
6. Preserve old packages and installation backup; verify installed hashes if OBS is closed.

Completed: Windows 1.11.0 built; all four native suites, 515 dock checks, formatting and installer fixtures passed. Installed only after checking OBS was closed; package hashes verified with rollback backup. Linux/Flatpak compile and desktop checks remain for their CI/platforms. No push or release.
