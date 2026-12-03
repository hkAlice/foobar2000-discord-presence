#include "presence_model.h"
#include "json.h"
#include <tuple>

namespace dpresence {

bool same_settings(const PresenceSettings& a, const PresenceSettings& b) {
    const auto fields = [](const PresenceSettings& value) {
        return std::tie(value.enabled, value.showArt, value.activityType, value.pauseMode, value.folderMode,
            value.appId, value.fallbackImage, value.fmtDetails, value.fmtState, value.fmtLargeText,
            value.fmtQuality, value.includedFolders, value.excludedFolders, value.skipExpression);
    };
    return fields(a) == fields(b);
}

const char* visibility_text(Visibility reason) {
    switch (reason) {
    case Visibility::visible: return "Visible";
    case Visibility::stopped: return "Nothing playing";
    case Visibility::disabled: return "Presence off";
    case Visibility::paused: return "Hidden while paused";
    case Visibility::excluded: return "Excluded folder";
    case Visibility::not_included: return "Outside included folders";
    case Visibility::unsupported_path: return "Unsupported source";
    case Visibility::skip: return "Hidden by Skip";
    case Visibility::invalid_rule: return "Invalid filter";
    }
    return "Hidden";
}

Visibility visibility_for(const Snapshot& track, const PresenceSettings& settings) {
    if (!settings.enabled) return Visibility::disabled;
    if (track.visibility != Visibility::visible) return track.visibility;
    if (!track.active) return Visibility::stopped;
    if (track.paused && settings.pauseMode == pause_clear) return Visibility::paused;
    return Visibility::visible;
}

Visibility evaluate_skip(const std::string& result) {
    if (result == "1") return Visibility::skip;
    if (result.empty() || result == "0") return Visibility::visible;
    return Visibility::invalid_rule;
}

std::string sanitize_field(std::string text) {
    constexpr size_t limit = 128;
    if (text.size() > limit) {
        size_t cut = limit;
        while (cut > 0 && (static_cast<unsigned char>(text[cut]) & 0xc0) == 0x80) --cut;
        text.resize(cut);
    }
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t')) text.pop_back();
    if (text.size() == 1) text += ' ';
    return text;
}

std::string artwork_key(const Snapshot& track) {
    return track.artist + "\n" + track.album + "\n" + track.title;
}

ActivityView make_activity_view(const Snapshot& track, const PresenceSettings& settings,
                                const std::string& artworkUrl) {
    ActivityView view;
    view.visible = visibility_for(track, settings) == Visibility::visible;
    if (!view.visible) return view;
    view.type = settings.activityType;
    view.name = sanitize_field(track.artist);
    if (view.name.empty()) view.name = "Music";
    view.details = sanitize_field(track.details);
    view.state = sanitize_field(track.state);
    std::string cover = track.largeText;
    if (!track.quality.empty()) {
        if (!cover.empty()) cover += " | ";
        cover += track.quality;
    }
    view.coverText = sanitize_field(cover);
    view.image = settings.showArt && !artworkUrl.empty() ? artworkUrl : settings.fallbackImage;
    if (!track.paused) {
        view.startEpoch = track.startEpoch;
        view.endEpoch = track.endEpoch;
    }
    return view;
}

std::string activity_json(const ActivityView& view) {
    if (!view.visible) return {};
    // Name controls both the card header and compact status, independently of the
    // user-editable state pattern. No small image means no corner badge.
    std::string out = "{\"type\":" + std::to_string(view.type) +
                      ",\"name\":" + json::quote(view.name.c_str()) +
                      ",\"status_display_type\":0";
    if (!view.details.empty()) out += ",\"details\":" + json::quote(view.details.c_str());
    if (!view.state.empty()) out += ",\"state\":" + json::quote(view.state.c_str());
    if (view.startEpoch != 0) {
        out += ",\"timestamps\":{\"start\":" + std::to_string(view.startEpoch);
        if (view.endEpoch != 0) out += ",\"end\":" + std::to_string(view.endEpoch);
        out += "}";
    }
    if (!view.image.empty()) {
        out += ",\"assets\":{\"large_image\":" + json::quote(view.image.c_str());
        if (!view.coverText.empty()) out += ",\"large_text\":" + json::quote(view.coverText.c_str());
        out += "}";
    }
    return out + "}";
}

} // namespace dpresence
