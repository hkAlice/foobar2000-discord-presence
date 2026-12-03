#include "stdafx.h"
#include "presence.h"
#include "artwork.h"
#include "config.h"
#include "discord_ipc.h"
#include "folder_filter.h"
#include "presence_worker.h"
#include <memory>

namespace dpresence {
namespace {

class PresenceService {
public:
    static PresenceService& get() {
        static PresenceService instance;
        return instance;
    }
    void start() { m_worker.start(); }
    void stop() { m_worker.stop(); }
    void post(const Snapshot& track, const PresenceSettings& settings) { m_worker.post(track, settings); }
    std::string artwork_for(const Snapshot& track) const { return m_worker.artwork_for(track); }
    std::string status() const { return m_worker.status(); }

private:
    PresenceService() : m_worker(m_ipc, [this](const Snapshot& track, const PresenceWorker::Cancelled& cancelled) {
        return m_art.lookup(track.artist, track.album, track.title, cancelled);
    }, [](const std::string& message) { log("%s", message.c_str()); }, PresenceWorker::Timing{}) {}
    DiscordIpc m_ipc{[](const std::string& message) { console::printf("Discord Presence: %s", message.c_str()); }};
    ArtworkCache m_art;
    PresenceWorker m_worker;
};

class Formatter {
public:
    explicit Formatter(const PresenceSettings& settings) : m_settings(settings), m_folders(settings) {
        auto compiler = titleformat_compiler::get();
        compiler->compile_safe_ex(m_details, settings.fmtDetails.c_str());
        compiler->compile_safe_ex(m_state, settings.fmtState.c_str());
        compiler->compile_safe_ex(m_largeText, settings.fmtLargeText.c_str());
        compiler->compile_safe_ex(m_quality, settings.fmtQuality.c_str());
        compiler->compile_safe_ex(m_artist, "[%artist%]");
        compiler->compile_safe_ex(m_album, "[%album%]");
        compiler->compile_safe_ex(m_title, "[%title%]");
        m_skipValid = settings.skipExpression.empty() || compiler->compile(m_skip, settings.skipExpression.c_str());
    }

    Snapshot current(PresencePreview* diagnostic = nullptr) const {
        Snapshot out;
        if (!m_settings.enabled) { out.visibility = Visibility::disabled; return out; }
        auto playback = playback_control::get();
        metadb_handle_ptr track;
        if (!playback->is_playing() || !playback->get_now_playing(track) || track.is_empty()) return out;
        const std::string source = track->get_path();
        pfc::string8 native;
        // Let the player's filesystem implementation unwrap native locations.
        filesystem::g_get_native_path(source.c_str(), native);
        std::string problem;
        out.visibility = m_folders.evaluate(native.c_str(), diagnostic ? &problem : nullptr);
        if (out.visibility == Visibility::unsupported_path && source != native.c_str()) {
            // Retain support for RFC-style file URLs as well as native paths.
            out.visibility = m_folders.evaluate(source, diagnostic ? &problem : nullptr);
        }
        if (diagnostic) {
            diagnostic->sourcePath = source;
            diagnostic->nativePath = native.c_str();
            diagnostic->pathProblem = problem;
        }
        if (out.visibility != Visibility::visible) return out;
        if (!m_skipValid) { out.visibility = Visibility::invalid_rule; return out; }
        if (!m_skip.is_empty()) {
            bool evaluated = false;
            const auto result = format(playback, m_skip, &evaluated);
            out.visibility = evaluated ? evaluate_skip(result) : Visibility::invalid_rule;
            if (out.visibility != Visibility::visible) return out;
        }
        out.active = true;
        out.paused = playback->is_paused();
        if (out.paused && m_settings.pauseMode == pause_clear) return out;
        const double position = playback->playback_get_position();
        const double length = playback->playback_get_length_ex();
        out.startEpoch = static_cast<int64_t>(time(nullptr)) - static_cast<int64_t>(position);
        out.endEpoch = length > 0 ? out.startEpoch + static_cast<int64_t>(length) : 0;
        out.details = format(playback, m_details);
        out.state = format(playback, m_state);
        out.largeText = format(playback, m_largeText);
        out.quality = format(playback, m_quality);
        out.artist = format(playback, m_artist);
        out.album = format(playback, m_album);
        out.title = format(playback, m_title);
        return out;
    }

private:
    static std::string format(playback_control::ptr playback, titleformat_object::ptr script, bool* evaluated = nullptr) {
        pfc::string_formatter text;
        if (evaluated) *evaluated = false;
        if (script.is_empty() || !playback->playback_format_title(nullptr, text, script, nullptr,
                                               playback_control::display_level_all)) return {};
        if (evaluated) *evaluated = true;
        return text.c_str();
    }
    PresenceSettings m_settings;
    FolderFilter m_folders;
    bool m_skipValid = true;
    titleformat_object::ptr m_details, m_state, m_largeText, m_quality;
    titleformat_object::ptr m_artist, m_album, m_title, m_skip;
};

std::unique_ptr<Formatter> g_formatter;
PresenceSettings g_settings;

void push_current_state() {
    if (g_formatter) PresenceService::get().post(g_formatter->current(), g_settings);
}

class PresenceCallback : public play_callback_static {
public:
    unsigned get_flags() override {
        return flag_on_playback_new_track | flag_on_playback_stop | flag_on_playback_pause |
               flag_on_playback_seek | flag_on_playback_dynamic_info_track | flag_on_playback_edited;
    }
    void on_playback_new_track(metadb_handle_ptr) override { push_current_state(); }
    void on_playback_stop(play_control::t_stop_reason reason) override {
        // A skip briefly stops playback before the next track is opened.
        // Its new-track callback will apply filtering before publishing anything.
        if (reason != play_control::stop_reason_starting_another) push_current_state();
    }
    void on_playback_pause(bool) override { push_current_state(); }
    void on_playback_seek(double) override { push_current_state(); }
    void on_playback_edited(metadb_handle_ptr) override { push_current_state(); }
    void on_playback_dynamic_info_track(const file_info&) override { push_current_state(); }
    void on_playback_starting(play_control::t_track_command, bool) override {}
    void on_playback_dynamic_info(const file_info&) override {}
    void on_playback_time(double) override {}
    void on_volume_change(float) override {}
};
FB2K_SERVICE_FACTORY(PresenceCallback);

class PresenceInitQuit : public initquit {
public:
    void on_init() override {
        PresenceService::get().start();
        refresh_presence();
    }
    void on_quit() override { PresenceService::get().stop(); }
};
FB2K_SERVICE_FACTORY(PresenceInitQuit);

} // namespace

void refresh_presence() {
    g_settings = read_settings();
    g_formatter = std::make_unique<Formatter>(g_settings);
    push_current_state();
}

bool validate_settings(const PresenceSettings& settings, std::string& error) {
    if (settings.folderMode != folders_all &&
        (!FolderFilter::validate_list(settings.excludedFolders) ||
         (settings.folderMode == folders_whitelist && !FolderFilter::validate_list(settings.includedFolders)))) {
        error = "Use absolute folder paths, one per line.";
        return false;
    }
    if (!settings.skipExpression.empty()) {
        titleformat_object::ptr script;
        if (!titleformat_compiler::get()->compile(script, settings.skipExpression.c_str())) {
            error = "Invalid Skip expression.";
            return false;
        }
    }
    if (settings.appId.size() < 10 || settings.appId.size() > 20 ||
        settings.appId.find_first_not_of("0123456789") != std::string::npos) {
        error = "Invalid application ID.";
        return false;
    }
    error.clear();
    return true;
}

PresencePreview preview_presence(const PresenceSettings& settings) {
    PresencePreview preview;
    preview.track = Formatter(settings).current(&preview);
    preview.unapplied = !same_settings(settings, read_settings());
    preview.discordStatus = PresenceService::get().status();
    // A blocked real track never becomes a sample or starts an artwork lookup.
    if (preview.track.visibility == Visibility::stopped) {
        preview.sample = true;
        preview.track.active = true;
        preview.track.visibility = Visibility::visible;
        preview.track.artist = "Artist";
        preview.track.album = "Album";
        preview.track.title = "Track title";
        file_info_impl info;
        info.meta_set("ARTIST", "Artist");
        info.meta_set("ALBUM", "Album");
        info.meta_set("TITLE", "Track title");
        info.info_set("codec", "FLAC");
        const auto sample = [&](const std::string& pattern) {
            titleformat_object::ptr script;
            titleformat_compiler::get()->compile_safe_ex(script, pattern.c_str());
            pfc::string8 text;
            script->run_simple(make_playable_location("file://C:\\Music\\Sample.flac", 0), &info, text);
            return std::string(text.c_str());
        };
        preview.track.details = sample(settings.fmtDetails);
        preview.track.state = sample(settings.fmtState);
        preview.track.largeText = sample(settings.fmtLargeText);
        preview.track.quality = sample(settings.fmtQuality);
        preview.track.startEpoch = static_cast<int64_t>(time(nullptr)) - 45;
        preview.track.endEpoch = preview.track.startEpoch + 240;
    }
    preview.visibility = visibility_for(preview.track, settings);
    preview.view = make_activity_view(preview.track, settings,
        preview.sample ? std::string() : PresenceService::get().artwork_for(preview.track));
    return preview;
}

} // namespace dpresence
