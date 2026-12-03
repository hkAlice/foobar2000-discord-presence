#pragma once

#include "presence_model.h"
#include <chrono>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>

namespace dpresence {

class PresenceTransport {
public:
    virtual ~PresenceTransport() = default;
    virtual bool connect(const char* appId) = 0;
    virtual void close() = 0;
    virtual bool connected() const = 0;
    virtual bool set_activity(const std::string& activity) = 0;
    virtual bool poll() = 0;
    virtual std::string status() const { return connected() ? "Connected" : "Not connected"; }
};

class PresenceWorker {
public:
    using Cancelled = std::function<bool()>;
    using Lookup = std::function<std::string(const Snapshot&, const Cancelled&)>;
    using Logger = std::function<void(const std::string&)>;
    struct Timing {
        std::chrono::milliseconds update{2500}, reconnect{15000}, poll{250};
        std::chrono::milliseconds artworkWait{3000};
    };

    PresenceWorker(PresenceTransport& transport, Lookup lookup, Logger logger, Timing timing);
    ~PresenceWorker();
    void start();
    void stop();
    void post(const Snapshot& track, const PresenceSettings& settings);
    std::string artwork_for(const Snapshot& track) const;
    std::string status() const;

private:
    void run();
    void run_artwork();
    PresenceTransport& m_transport;
    Lookup m_lookup;
    Logger m_log;
    Timing m_timing;
    mutable std::mutex m_mutex;
    std::condition_variable m_wake, m_artWake;
    std::thread m_thread, m_artThread;
    bool m_running = false, m_changed = false, m_artPending = false, m_artReady = true;
    uint64_t m_revision = 0, m_artToken = 0;
    Snapshot m_latest;
    PresenceSettings m_settings;
    std::string m_artKey, m_artUrl;
    std::chrono::steady_clock::time_point m_artDeadline{};
    std::string m_status = "Not connected";
};

} // namespace dpresence
