#pragma once
#include <obs-module.h>
#define SETTING_CAPTURE_AUDIO "capture_audio"
void setup_audio_source(obs_source_t *parent, obs_source_t **child, const char *app_target, bool enabled);
void populate_pw_audio_apps(obs_property_t *app_prop);
static inline bool audio_capture_available(void) { return true; }
static inline void destroy_audio_source(obs_source_t *parent, obs_source_t **child) { setup_audio_source(parent, child, NULL, false); }
