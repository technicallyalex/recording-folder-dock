# Localization

Only English is shipped. OBS loads `en-US.ini` and merges its selected locale when a matching catalog is installed. The Qt bridge handles `FolderDock`, `AboutUpdates`, `PresetInspector` and `FolderHealth`; it leaves OBS and other plugins untouched. Restart OBS after changing language.

## Add or update a translation

1. Run `python data/locale/update-catalog.py` after changing source strings.
2. Copy `en-US.ini` to the OBS locale name, such as `de-DE.ini`.
3. Translate values while preserving keys, placeholders (`%1`, `%2`, `%L1`), markup and escaped newlines.
4. Build with tests enabled and check the translated UI with long text, narrow docks and larger fonts.

Missing/empty values and placeholder mismatches fall back to the original English Qt text. Catalog keys encode UTF-8 context, source and disambiguation as `Qt.<context>.<source>.<comment>`; bytes other than ASCII letters, digits, underscores and hyphens are percent escaped.

## Extraction rules

The extractor recognizes literal `tr(...)` calls in its declared widget files, explicit `QCoreApplication::translate("Context", "literal")` calls for plugin contexts, `uiText(...)` in the filename workspace, and fixed-context `message(...)` calls in `filesystem-probe.cpp`.

Keep messages as complete adjacent C++ string literals. Add a context-aware extraction rule before introducing a new wrapper; dynamic source strings cannot be extracted. The standalone helper does not install the OBS translator, so the parent plugin translates its health errors again.

## Limits and checks

The current UI has no numerus messages. The bridge declines calls with `n >= 0`, retaining Qt's `%n` substitution and fallback. Translated plural forms require a future Qt QM catalog with language-specific rules; do not add one/other rules to these INIs. The pinned Windows Qt bundle does not include `lupdate` or `lrelease`.

[localization-tests.cpp](../../tests/localization-tests.cpp) checks an expanded pseudo-language fixture in memory and reads the generated INI through libobs's public text-lookup API. It does not touch an installed OBS profile; the fixture is not a shipped translation.

[Development](../../docs/DEVELOPMENT.md) · [README](../../README.md)
