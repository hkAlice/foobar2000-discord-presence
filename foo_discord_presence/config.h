#pragma once

#include <SDK/cfg_var.h>

namespace dpresence {

// Activity types as understood by Discord.
enum {
    activity_listening = 2,
    activity_playing = 0,
};

// What to do with the presence while playback is paused.
enum {
    pause_show_paused = 0,  // keep the presence, swap the badge, freeze the progress bar
    pause_clear = 1,        // remove the presence entirely
};

extern cfg_bool cfg_enabled;
extern cfg_bool cfg_showArt;
extern cfg_string cfg_appId;
extern cfg_string cfg_fmtDetails;
extern cfg_string cfg_fmtState;
extern cfg_string cfg_fmtLargeText;
extern cfg_string cfg_fmtQuality;
extern cfg_uint cfg_activityType;
extern cfg_uint cfg_pauseMode;

// Defaults, shared with the preferences page's Reset button.
extern const char default_appId[];
extern const char default_fmtDetails[];
extern const char default_fmtState[];
extern const char default_fmtLargeText[];
extern const char default_fmtQuality[];
constexpr bool default_enabled = true;
constexpr bool default_showArt = true;
constexpr unsigned default_activityType = activity_listening;
constexpr unsigned default_pauseMode = pause_show_paused;

// Advanced preferences (Preferences > Advanced > Tools > Discord Presence).
extern advconfig_checkbox_factory cfg_debugLog;
extern advconfig_string_factory cfg_imagePlaying;
extern advconfig_string_factory cfg_imagePaused;
extern advconfig_string_factory cfg_imageFallback;

void log(const char* fmt, ...);

} // namespace dpresence
