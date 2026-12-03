#pragma once

#include <SDK/cfg_var.h>
#include "presence_model.h"

namespace dpresence {

extern cfg_bool cfg_enabled;
extern cfg_bool cfg_showArt;
extern cfg_string cfg_appId;
extern cfg_string cfg_fmtDetails;
extern cfg_string cfg_fmtState;
extern cfg_string cfg_fmtLargeText;
extern cfg_string cfg_fmtQuality;
extern cfg_uint cfg_activityType;
extern cfg_uint cfg_pauseMode;
extern cfg_uint cfg_folderMode;
extern cfg_string cfg_includedFolders;
extern cfg_string cfg_excludedFolders;
extern cfg_string cfg_skipExpression;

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
constexpr unsigned default_folderMode = folders_all;

// Advanced preferences (Preferences > Advanced > Tools > Discord Presence).
extern advconfig_checkbox_factory cfg_debugLog;
extern advconfig_string_factory cfg_imageFallback;

PresenceSettings read_settings();

void log(const char* fmt, ...);

} // namespace dpresence
