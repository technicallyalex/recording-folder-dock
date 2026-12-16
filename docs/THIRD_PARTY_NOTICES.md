# Licensing, attribution and distribution

These notices describe the project's license, dependencies, assets and AI-assisted development. Historical package-review results are identified separately below.

## Project license and provenance

The source headers and README specify **GPL-2.0-or-later**. The root [LICENSE](../LICENSE) contains the GPL version 2 text; the "or later" permission comes from the project's notices, not GitHub's automatic license badge. Retain copyright/license notices and comply with the applicable GPL version when modifying or distributing covered work. Binary distribution also requires satisfying its corresponding-source obligations; a binary download alone is not a complete source delivery.

The project is based on the [OBS plugin template](https://github.com/obsproject/obs-plugintemplate), as recorded in [DEVELOPMENT.md](DEVELOPMENT.md). Template-derived build support and helper files retain upstream terms. The exact template revision and complete mapping of inherited files are not recorded. Template-derived support headers carry SPDX license notices and provenance comments without invented authors or years.

## Dependencies and build tools

| Component | Evidence and role | Licensing scope |
| --- | --- | --- |
| OBS Studio, libobs and frontend API | Linked in [CMakeLists.txt](../CMakeLists.txt). Windows source version 31.1.1 is hash-pinned in [buildspec.json](../buildspec.json). | OBS has its own [GPL notices and source](https://github.com/obsproject/obs-studio/tree/31.1.1); preserve applicable upstream notices. |
| Qt 6 Core, Gui, Widgets and Network | Linked in CMake; Gui also supplies Windows application icons in the helper. Windows uses the OBS-provided Qt archive dated 2025-07-11. | [Qt offers multiple licensing options](https://doc.qt.io/qt-6/licensing.html). Use the terms and third-party notices for the actual modules and build. The project's GPL-2.0-or-later notice does not establish that every Qt combination can be distributed under GPLv2 alone. |
| OBS prebuilt dependencies | Separate hash-pinned archive in buildspec.json. | A bundle may contain components under several licenses; the plugin license does not relicense that archive. Retain its component notices if redistributing any of it. |
| Linux OBS/Qt and Flatpak runtime/SDK | Native Linux uses installed packages; Flatpak derives its SDK from the installed stable OBS runtime. | These versions can vary by environment. Native package inventories and Flatpak resolved refs/commits are recorded as build evidence, without promising a full distribution snapshot or byte-identical reproduction. Review the supplying distribution/runtime's licenses and exact dependency inventory. |
| CMake, compiler/SDK, Ninja, Python, Flatpak and formatting/CI tools | Build/development tools described in DEVELOPMENT.md and scripts. | Tool licenses remain separate; their use does not grant rights to redistribute toolchains or bundled runtimes. |

## Assets and attribution

`media/*.png` are documentation screenshots. DEVELOPMENT.md and `scripts/capture-screenshots.cpp` describe rendering the real Qt plugin widgets with demonstration data. This supports screenshot provenance, not a separate grant for any upstream theme, font, logo, or other material appearing in an image. No standalone media license is recorded. OBS and Qt names identify dependencies; no endorsement or trademark rights are granted here.

The outline UI icons in `src/dock-icons.hpp` are project-authored painter geometry, not an external icon pack. They follow the project's source license. The screenshot fixtures for the updated interface still use demonstration colors and sample paths; they are not proof of live OBS theme behavior.

## Review history and limits

The [historical notices](https://github.com/technicallyalex/recording-folder-dock/blob/5bdf63adbecc854ef6846b0d69a0f2845e72fe4b/docs/THIRD_PARTY_NOTICES.md) retain the 2026-10-31 provenance review, v1.4.0 package inspection and earlier development disclosures. That inspection did not establish current-release payload or complete Flatpak notice coverage.

For each release, retain its exact source revision, build scripts, dependency versions/notices and any required source for redistributed dependencies. Build/test results do not certify a complete corresponding-source delivery. Full template attribution, dependency redistribution terms and Flatpak payload coverage remain to be verified before claiming complete compliance.

## AI-assisted development disclosure

Development uses ChatGPT and OpenAI Codex assistance. See [the maintainer's original disclosure](https://github.com/technicallyalex/recording-folder-dock/commit/7da2a78a85f11a3479d6d6ccaa18795d8f10d582) and the historical notices above. Codex also assisted v1.12's interface, filename workflows, QA and documentation. No complete model-by-model or file-by-file AI provenance inventory is recorded.

[Back to the README](../README.md) · [Development](DEVELOPMENT.md)
