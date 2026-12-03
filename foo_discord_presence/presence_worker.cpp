#include "presence_worker.h"
#include <exception>
#include <utility>

namespace dpresence {

PresenceWorker::PresenceWorker(PresenceTransport& transport, Lookup lookup, Logger logger, Timing timing)
    : m_transport(transport), m_lookup(std::move(lookup)), m_log(std::move(logger)), m_timing(timing) {}

PresenceWorker::~PresenceWorker() { stop(); }

void PresenceWorker::start() {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_running) return;
    m_running = true;
    m_thread = std::thread([this] { run(); });
    m_artThread = std::thread([this] { run_artwork(); });
}

void PresenceWorker::stop() {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_running = false;
    }
    m_wake.notify_all();
    m_artWake.notify_all();
    if (m_thread.joinable()) m_thread.join();
    if (m_artThread.joinable()) m_artThread.join();
}

void PresenceWorker::post(const Snapshot& track, const PresenceSettings& settings) {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_latest = track;
        m_settings = settings;
        ++m_revision;
        m_changed = true;
        const std::string key = settings.showArt && visibility_for(track, settings) == Visibility::visible
            ? artwork_key(track) : std::string();
        if (key != m_artKey) {
            m_artKey = key;
            m_artUrl.clear();
            ++m_artToken;
            m_artPending = !key.empty();
            m_artReady = key.empty();
            m_artDeadline = std::chrono::steady_clock::now() + m_timing.artworkWait;
        }
    }
    m_wake.notify_all();
    m_artWake.notify_all();
}

std::string PresenceWorker::artwork_for(const Snapshot& track) const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return artwork_key(track) == m_artKey ? m_artUrl : std::string();
}

std::string PresenceWorker::status() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_status;
}

void PresenceWorker::run_artwork() {
    for (;;) {
        Snapshot track;
        uint64_t token;
        {
            std::unique_lock<std::mutex> lock(m_mutex);
            m_artWake.wait(lock, [this] { return !m_running || m_artPending; });
            if (!m_running) return;
            track = m_latest;
            token = m_artToken;
            m_artPending = false;
        }
        const Cancelled cancelled = [this, token] {
            std::lock_guard<std::mutex> lock(m_mutex);
            return !m_running || token != m_artToken;
        };
        std::string url;
        try {
            if (!cancelled()) url = m_lookup(track, cancelled);
        } catch (const std::exception&) {
            if (m_log) m_log("artwork lookup failed");
        }
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            // Even A -> blocked -> A invalidates the first A request.
            if (!m_running || token != m_artToken) continue;
            m_artUrl = std::move(url);
            m_artReady = true; // A completed miss also releases the next track.
            ++m_revision;
            m_changed = true;
        }
        m_wake.notify_all();
    }
}

void PresenceWorker::run() {
    using Clock = std::chrono::steady_clock;
    Clock::time_point lastAttempt{}, lastSend{};
    std::string connectedApp, attemptedApp, lastSent, lastTrackKey;
    bool haveSent = false;
    for (;;) {
        Snapshot track;
        PresenceSettings settings;
        std::string art;
        bool artReady;
        Clock::time_point artDeadline;
        uint64_t revision;
        {
            std::unique_lock<std::mutex> lock(m_mutex);
            m_wake.wait_for(lock, m_timing.poll, [this] { return !m_running || m_changed; });
            if (!m_running) break;
            track = m_latest;
            settings = m_settings;
            art = m_artUrl;
            artReady = m_artReady;
            artDeadline = m_artDeadline;
            revision = m_revision;
            m_status = m_transport.status();
            m_changed = false;
        }
        if (m_transport.connected() && connectedApp != settings.appId) {
            m_transport.set_activity({});
            m_transport.close();
        }
        if (m_transport.connected() && !m_transport.poll()) haveSent = false;
        const bool visible = visibility_for(track, settings) == Visibility::visible;
        if (!m_transport.connected()) {
            if (!visible) continue;
            const auto now = Clock::now();
            if (attemptedApp == settings.appId && lastAttempt != Clock::time_point{} &&
                now - lastAttempt < m_timing.reconnect) continue;
            lastAttempt = now;
            attemptedApp = settings.appId;
            if (!m_transport.connect(settings.appId.c_str())) continue;
            connectedApp = settings.appId;
            lastSend = {};
            haveSent = false;
        }
        const std::string trackKey = visible ? artwork_key(track) : std::string();
        // Keep an existing card intact until the next track's cover is ready.
        // Startup and hidden states never wait; slow lookups get a bounded grace.
        if (visible && haveSent && !lastSent.empty() && trackKey != lastTrackKey &&
            !artReady && Clock::now() < artDeadline) continue;
        const std::string activity = activity_json(make_activity_view(track, settings, art));
        if (haveSent && activity == lastSent) {
            if (!settings.enabled) m_transport.close();
            continue;
        }
        // Hidden states bypass ordinary update throttling and never wait for art.
        if (visible && lastSend != Clock::time_point{} && Clock::now() - lastSend < m_timing.update) continue;
        {
            // Serialize the final write with post(): no superseded snapshot can
            // be written after a new filtering decision has been posted.
            std::lock_guard<std::mutex> lock(m_mutex);
            if (!m_running || revision != m_revision) continue;
            if (m_transport.set_activity(activity)) {
                lastSend = Clock::now();
                lastSent = activity;
                lastTrackKey = trackKey;
                haveSent = true;
                if (m_log) m_log(activity.empty() ? "cleared" : "sent " + activity);
            }
            if (!settings.enabled) m_transport.close();
        }
    }
    if (m_transport.connected()) {
        m_transport.set_activity({});
        m_transport.close();
    }
    std::lock_guard<std::mutex> lock(m_mutex);
    m_status = m_transport.status();
}

} // namespace dpresence
