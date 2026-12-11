// SPDX-License-Identifier: GPL-2.0-or-later
// Derived from the OBS Project obs-plugintemplate support helper.
// See docs/THIRD_PARTY_NOTICES.md for provenance limits.
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>

extern const char *PLUGIN_NAME;
extern const char *PLUGIN_VERSION;

void obs_log(int log_level, const char *format, ...);
extern void blogva(int log_level, const char *format, va_list args);

#ifdef __cplusplus
}
#endif
