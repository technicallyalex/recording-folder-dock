# Recording filename prefixes

Approved UI: add optional Filename label column to preset manager and Filenames settings with two independent switches. Prefix, never suffix. Preserve OBS filename template after prefix. Blank label falls back to foreground executable without .exe when enabled; no match leaves original format. Defaults off. Do not rename active files. Keep dock compact.

Implementation: sanitize filename labels, select label from unique active destination preset, track foreground executable asynchronously without a game database, temporarily supply prefixed OBS Output/FilenameFormatting during RECORDING_STARTING and restore the original user/default value after setup. Do not persist or compound prefixes. Guard profile changes and shutdown. Initial scope: recording filenames, not replay filenames. Flatpak manual labels supported; unlinked executable fallback needs Windows foreground detection.

Validation: native tests for precedence, invalid characters/tokens, persistence, cancellation, profile changes, repeated recordings and template restoration. Capture real Qt settings/editor in light and dark and inspect clipping. Build versioned 1.7.0 local test package; install only if OBS closed. No release.
