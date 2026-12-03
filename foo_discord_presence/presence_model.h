#pragma once

#include <cstdint>
#include <string>

namespace dpresence {

enum : unsigned { activity_playing = 0, activity_listening = 2 };
enum : unsigned { pause_show_paused = 0, pause_clear = 1 };
enum : unsigned { folders_all = 0, folders_blacklist = 1, folders_whitelist = 2 };

enum class Visibility { visible, stopped, disabled, paused, excluded, not_included,
                        unsupported_path, skip, invalid_rule };

struct PresenceSettings {
    bool enabled = true;
    bool showArt = true;
    unsigned activityType = activity_listening;
    unsigned pauseMode = pause_show_paused;
    unsigned folderMode = folders_all;
    std::string appId;
    std::string fallbackImage;
    std::string fmtDetails, fmtState, fmtLargeText, fmtQuality;
    std::string includedFolders, excludedFolders, skipExpression;
};

struct Snapshot {
    bool active = false;
    bool paused = false;
    Visibility visibility = Visibility::stopped;
    std::string details, state, largeText, quality;
    std::string artist, album, title;
    int64_t startEpoch = 0;
    int64_t endEpoch = 0;
};

struct ActivityView {
    bool visible = false;
    std::string name, details, state, coverText, image;
    unsigned type = activity_listening;
    int64_t startEpoch = 0;
    int64_t endEpoch = 0;
};

const char* visibility_text(Visibility reason);
bool same_settings(const PresenceSettings& a, const PresenceSettings& b);
Visibility visibility_for(const Snapshot& track, const PresenceSettings& settings);
Visibility evaluate_skip(const std::string& result);
std::string sanitize_field(std::string text);
std::string artwork_key(const Snapshot& track);
ActivityView make_activity_view(const Snapshot& track, const PresenceSettings& settings,
                                const std::string& artworkUrl = {});
std::string activity_json(const ActivityView& view);

} // namespace dpresence
