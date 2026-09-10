#include "stdafx.h"
#include "presence.h"
#include "artwork.h"
#include "config.h"
#include "discord_ipc.h"
#include "json.h"

namespace dpresence {

namespace {

// Discord rejects text fields shorter than 2 or longer than 128 characters and
// drops the whole activity when one of them is malformed.
constexpr size_t k_maxFieldBytes = 128;

// Discord rate-limits presence updates. This stays well under the limit while
// still feeling immediate on a track change.
constexpr unsigned k_minUpdateIntervalMs = 2500;
constexpr unsigned k_reconnectIntervalMs = 15000;

std::string sanitize(std::string text) {
    if (text.size() > k_maxFieldBytes) {
        size_t cut = k_maxFieldBytes;
        // Do not slice a UTF-8 sequence in half.
        while (cut > 0 && (static_cast<unsigned char>(text[cut]) & 0xc0) == 0x80) --cut;
        text.resize(cut);
    }

    while (!text.empty() && (text.back() == ' ' || text.back() == '\t')) text.pop_back();

    // Discord treats a single character as invalid, so pad it out.
    if (text.size() == 1) text += ' ';

    return text;
}

struct Snapshot {
    bool active = false;
    bool paused = false;
    std::string details;
    std::string state;
    std::string largeText;
    std::string quality;
    std::string artist;
    std::string album;
    std::string title;
    // Wall clock seconds, fixed when the snapshot is taken rather than when it is
    // sent. Deriving these at send time would restart Discord's progress bar on
    // every resend, because a later "now" minus the same stale position moves the
    // start forward. endEpoch is 0 for a stream with no known length.
    int64_t startEpoch = 0;
    int64_t endEpoch = 0;
};

class PresenceService {
public:
    static PresenceService& get() {
        static PresenceService instance;
        return instance;
    }

    void start() {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_thread.joinable()) return;
        m_running = true;
        m_thread = std::thread([this] { run(); });
    }

    void stop() {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (!m_running) return;
            m_running = false;
        }
        m_wake.notify_all();
        if (m_thread.joinable()) m_thread.join();
    }

    void post(const Snapshot& snapshot, const char* appId, bool enabled, bool showArt,
              unsigned activityType, unsigned pauseMode) {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_pending = snapshot;
            m_appId = appId;
            m_enabled = enabled;
            m_showArt = showArt;
            m_activityType = activityType;
            m_pauseMode = pauseMode;
            m_dirty = true;
        }
        m_wake.notify_all();
    }

private:
    void run() {
        Snapshot current;
        std::string appId;
        bool enabled = true;
        bool showArt = true;
        unsigned activityType = activity_listening;
        unsigned pauseMode = pause_show_paused;

        ULONGLONG lastSendTick = 0;
        ULONGLONG lastConnectAttempt = 0;
        std::string lastArtKey;
        std::string lastArtUrl;
        std::string lastSent;

        for (;;) {
            {
                std::unique_lock<std::mutex> lock(m_mutex);
                m_wake.wait_for(lock, std::chrono::milliseconds(k_reconnectIntervalMs),
                                [this] { return !m_running || m_dirty; });
                if (!m_running) break;

                if (m_dirty) {
                    current = m_pending;
                    appId = m_appId;
                    enabled = m_enabled;
                    showArt = m_showArt;
                    activityType = m_activityType;
                    pauseMode = m_pauseMode;
                    m_dirty = false;
                }
            }

            if (!enabled) {
                if (m_ipc.connected()) {
                    m_ipc.set_activity(std::string());
                    m_ipc.close();
                    lastSent.clear();
                }
                continue;
            }

            if (!m_ipc.connected()) {
                const ULONGLONG now = GetTickCount64();
                if (lastConnectAttempt != 0 && now - lastConnectAttempt < k_reconnectIntervalMs) {
                    continue;
                }
                lastConnectAttempt = now;
                if (!m_ipc.connect(appId.c_str())) continue;
                // A fresh connection carries no presence yet.
                lastSendTick = 0;
                lastSent.clear();
            }

            if (!m_ipc.poll()) continue;

            const bool clearPresence =
                !current.active || (current.paused && pauseMode == pause_clear);

            std::string activity;
            if (!clearPresence) {
                std::string artUrl;
                if (showArt) {
                    const std::string artKey =
                        current.artist + "\n" + current.album + "\n" + current.title;
                    if (artKey == lastArtKey) {
                        artUrl = lastArtUrl;
                    } else {
                        artUrl = m_art.lookup(current.artist, current.album, current.title);
                        lastArtKey = artKey;
                        lastArtUrl = artUrl;
                    }
                }
                activity = build_activity(current, artUrl, activityType);
            }

            // Coalesce bursts - a seek storm, or tags arriving right after a track
            // change - into a single update.
            const ULONGLONG now = GetTickCount64();
            if (lastSendTick != 0 && now - lastSendTick < k_minUpdateIntervalMs) {
                const unsigned remaining =
                    static_cast<unsigned>(k_minUpdateIntervalMs - (now - lastSendTick));
                std::unique_lock<std::mutex> lock(m_mutex);
                m_wake.wait_for(lock, std::chrono::milliseconds(remaining),
                                [this] { return !m_running || m_dirty; });
                if (!m_running) break;
                if (m_dirty) continue;  // newer state arrived; rebuild from it
            }

            if (activity == lastSent) continue;

            if (m_ipc.set_activity(activity)) {
                lastSendTick = GetTickCount64();
                lastSent = activity;
                log("sent %s", activity.empty() ? "(cleared)" : activity.c_str());
            }
        }

        if (m_ipc.connected()) {
            m_ipc.set_activity(std::string());
            m_ipc.close();
        }
    }

    static std::string build_activity(const Snapshot& track, const std::string& artUrl,
                                      unsigned activityType) {
        const std::string details = sanitize(track.details);
        const std::string state = sanitize(track.state);
        const std::string quality = sanitize(track.quality);

        // The big image's tooltip is the only remaining place for a third line, so
        // the album and the quality string share it.
        std::string largeText = track.largeText;
        if (!quality.empty()) {
            if (!largeText.empty()) largeText += "  |  ";
            largeText += quality;
        }
        largeText = sanitize(largeText);

        std::string out = "{\"type\":" + std::to_string(activityType);
        if (!details.empty()) out += ",\"details\":" + json::quote(details.c_str());
        if (!state.empty()) out += ",\"state\":" + json::quote(state.c_str());

        // Timestamps drive Discord's own progress bar, so a playing track needs no
        // periodic updates. A paused track gets none, which freezes the bar.
        // These are copied verbatim from the snapshot so that rebuilding an
        // unchanged state produces byte-identical JSON, which the caller's
        // dedupe then drops instead of resending and restarting the bar.
        if (!track.paused && track.startEpoch != 0) {
            out += ",\"timestamps\":{\"start\":" + std::to_string(track.startEpoch);
            if (track.endEpoch != 0) {
                // Streams report no length; those get an elapsed counter only.
                out += ",\"end\":" + std::to_string(track.endEpoch);
            }
            out += "}";
        }

        pfc::string8 fallbackKey, playingKey, pausedKey;
        cfg_imageFallback.get(fallbackKey);
        cfg_imagePlaying.get(playingKey);
        cfg_imagePaused.get(pausedKey);

        const std::string largeImage =
            !artUrl.empty() ? artUrl : std::string(fallbackKey.c_str());
        const std::string smallImage = track.paused ? std::string(pausedKey.c_str())
                                                    : std::string(playingKey.c_str());

        std::string assets;
        if (!largeImage.empty()) {
            assets += "\"large_image\":" + json::quote(largeImage.c_str());
            if (!largeText.empty()) assets += ",\"large_text\":" + json::quote(largeText.c_str());
        }
        if (!smallImage.empty()) {
            if (!assets.empty()) assets += ",";
            assets += "\"small_image\":" + json::quote(smallImage.c_str());
            const std::string smallText =
                track.paused ? std::string("Paused") : quality;
            if (!smallText.empty()) {
                assets += ",\"small_text\":" + json::quote(sanitize(smallText).c_str());
            }
        }
        if (!assets.empty()) out += ",\"assets\":{" + assets + "}";

        out += "}";
        return out;
    }

    DiscordIpc m_ipc;
    ArtworkCache m_art;

    std::thread m_thread;
    std::mutex m_mutex;
    std::condition_variable m_wake;
    bool m_running = false;
    bool m_dirty = false;

    Snapshot m_pending;
    std::string m_appId;
    bool m_enabled = true;
    bool m_showArt = true;
    unsigned m_activityType = activity_listening;
    unsigned m_pauseMode = pause_show_paused;
};

// Compiled once and rebuilt whenever the patterns change in preferences.
class Formatter {
public:
    void reload() {
        auto compiler = titleformat_compiler::get();
        compiler->compile_safe_ex(m_details, cfg_fmtDetails.get().c_str());
        compiler->compile_safe_ex(m_state, cfg_fmtState.get().c_str());
        compiler->compile_safe_ex(m_largeText, cfg_fmtLargeText.get().c_str());
        compiler->compile_safe_ex(m_quality, cfg_fmtQuality.get().c_str());
        compiler->compile_safe_ex(m_artist, "[%artist%]");
        compiler->compile_safe_ex(m_album, "[%album%]");
        compiler->compile_safe_ex(m_title, "[%title%]");
        m_ready = true;
    }

    void fill(Snapshot& out) {
        if (!m_ready) reload();

        auto playback = playback_control::get();
        if (!playback->is_playing()) return;

        out.active = true;
        out.paused = playback->is_paused();
        const double position = playback->playback_get_position();
        double length = playback->playback_get_length_ex();
        if (length < 0.0) length = 0.0;

        // Anchor the bar to the wall clock at the moment the position is read.
        const int64_t anchor = static_cast<int64_t>(time(nullptr)) -
                               static_cast<int64_t>(position);
        out.startEpoch = anchor;
        out.endEpoch = length > 0.0 ? anchor + static_cast<int64_t>(length) : 0;

        out.details = format(playback, m_details);
        out.state = format(playback, m_state);
        out.largeText = format(playback, m_largeText);
        out.quality = format(playback, m_quality);
        out.artist = format(playback, m_artist);
        out.album = format(playback, m_album);
        out.title = format(playback, m_title);
    }

private:
    static std::string format(playback_control::ptr playback, titleformat_object::ptr script) {
        if (script.is_empty()) return std::string();
        pfc::string_formatter text;
        if (!playback->playback_format_title(nullptr, text, script, nullptr,
                                             playback_control::display_level_all)) {
            return std::string();
        }
        return std::string(text.c_str());
    }

    bool m_ready = false;
    titleformat_object::ptr m_details, m_state, m_largeText, m_quality;
    titleformat_object::ptr m_artist, m_album, m_title;
};

Formatter g_formatter;

void push_current_state() {
    Snapshot snapshot;
    g_formatter.fill(snapshot);

    PresenceService::get().post(snapshot, cfg_appId.get().c_str(), cfg_enabled.get(),
                                cfg_showArt.get(),
                                static_cast<unsigned>(cfg_activityType.get()),
                                static_cast<unsigned>(cfg_pauseMode.get()));
}

class PresenceCallback : public play_callback_static {
public:
    unsigned get_flags() override {
        return flag_on_playback_new_track | flag_on_playback_stop | flag_on_playback_pause |
               flag_on_playback_seek | flag_on_playback_dynamic_info_track |
               flag_on_playback_edited;
    }

    void on_playback_new_track(metadb_handle_ptr) override { push_current_state(); }
    void on_playback_stop(play_control::t_stop_reason) override { push_current_state(); }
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
        g_formatter.reload();
        PresenceService::get().start();
        push_current_state();
    }

    void on_quit() override {
        PresenceService::get().stop();
    }
};

FB2K_SERVICE_FACTORY(PresenceInitQuit);

} // namespace

void refresh_presence() {
    g_formatter.reload();
    push_current_state();
}

} // namespace dpresence
