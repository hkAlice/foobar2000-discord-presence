#include "folder_filter.h"
#include "presence_worker.h"
#include <atomic>
#include <iostream>
#include <map>
#include <stdexcept>
#include <vector>

using namespace dpresence;
using namespace std::chrono_literals;
#define CHECK(condition) do { if (!(condition)) throw std::runtime_error(#condition); } while (0)

void artwork_tests();

namespace {
Snapshot playing(const char* title = "Track") {
    Snapshot track;
    track.active = true;
    track.visibility = Visibility::visible;
    track.title = track.details = title;
    track.artist = track.state = "Artist";
    track.album = track.largeText = "Album";
    track.startEpoch = 100;
    track.endEpoch = 340;
    return track;
}

PresenceSettings settings() {
    PresenceSettings value;
    value.appId = "123456789012345678";
    value.fallbackImage = "cover";
    return value;
}

void filters() {
    auto reported = settings();
    reported.folderMode = folders_whitelist;
    reported.includedFolders = "I:\\Music\\General";
    const FolderFilter reportedFilter(reported);
    CHECK(reportedFilter.valid());
    CHECK(reportedFilter.evaluate("I:\\Music\\General\\Artist\\Album\\4 Track title.flac") == Visibility::visible);
    CHECK(reportedFilter.evaluate("file://I:\\Music\\General\\Artist\\Album\\4 Track title.flac") == Visibility::visible);
    CHECK(reportedFilter.evaluate("file://\\\\?\\I:\\Music\\General\\Artist\\Album\\4 Track title.flac") == Visibility::visible);
    std::string problem;
    CHECK(reportedFilter.evaluate("https://radio.example/track", &problem) == Visibility::unsupported_path);
    CHECK(!problem.empty());
    CHECK(reportedFilter.evaluate("I:\\Music\\General\\track.flac", &problem) == Visibility::visible);
    CHECK(problem.empty());
    auto cfg = settings();
    cfg.folderMode = folders_whitelist;
    cfg.includedFolders = "D:\\Music\r\n\\\\server\\share\\Music\nC:\\Música\n";
    cfg.excludedFolders = "D:\\Music\\Private";
    FolderFilter filter(cfg);
    CHECK(filter.valid());
    for (const auto* path : {"D:\\Music\\Artist\\track.flac", "file://d:\\MUSIC\\track.flac",
                             "file:///D:/Music/An%20Album/track.flac", "D:/Music/Album/../track.flac",
                             "\\\\?\\D:\\Music\\track.flac", "\\\\server\\SHARE\\music\\track.flac",
                             "C:\\MÚSICA\\track.flac"}) {
        CHECK(filter.evaluate(path) == Visibility::visible);
    }
    CHECK(filter.evaluate("D:\\Music\\Private\\track.flac") == Visibility::excluded);
    CHECK(filter.evaluate("D:\\Music\\Private.\\track.flac") != Visibility::visible);
    CHECK(filter.evaluate("D:\\Music\\Private \\track.flac") != Visibility::visible);
    CHECK(filter.evaluate("D:\\Music-private\\track.flac") == Visibility::not_included);
    CHECK(filter.evaluate("D:\\Music\\..\\Private\\track.flac") == Visibility::not_included);
    for (const auto* path : {"https://radio.example/live", "unpack://zip|D:\\Music\\a.zip|a.flac",
                             "D:Music\\track.flac", "track.flac", "\\\\.\\pipe\\track", ""}) {
        CHECK(filter.evaluate(path) == Visibility::unsupported_path);
    }
    cfg.includedFolders.clear();
    CHECK(FolderFilter(cfg).evaluate("D:\\Music\\track.flac") == Visibility::not_included);
    cfg.folderMode = folders_blacklist;
    CHECK(FolderFilter(cfg).evaluate("D:\\Other\\track.flac") == Visibility::visible);
    CHECK(FolderFilter(cfg).evaluate("https://radio.example/live") == Visibility::unsupported_path);
    cfg.excludedFolders = "relative\\folder";
    CHECK(!FolderFilter(cfg).valid());
    CHECK(FolderFilter(cfg).evaluate("D:\\Other\\track.flac") == Visibility::invalid_rule);
    cfg.folderMode = folders_all;
    CHECK(FolderFilter(cfg).evaluate("https://radio.example/live") == Visibility::visible);
    CHECK(FolderFilter::validate_list("\"D:\\Music\"\r\nD:\\Other\n"));
    CHECK(!FolderFilter::validate_list("D:\\Music\nnot absolute"));
    CHECK(!FolderFilter::validate_list("D:\\Music\\*"));
    cfg.folderMode = folders_whitelist;
    cfg.includedFolders = "D:\\";
    cfg.excludedFolders.clear();
    CHECK(FolderFilter(cfg).evaluate("D:\\Anything\\track.flac") == Visibility::visible);
    CHECK(FolderFilter(cfg).evaluate("C:\\Anything\\track.flac") == Visibility::not_included);
}

void presentation() {
    auto first = settings(), second = first;
    CHECK(same_settings(first, second));
    second.folderMode = folders_whitelist;
    CHECK(!same_settings(first, second));
    second = first;
    second.includedFolders = "I:\\Music\\General";
    CHECK(!same_settings(first, second));
    CHECK(evaluate_skip("1") == Visibility::skip);
    CHECK(evaluate_skip("0") == Visibility::visible);
    CHECK(evaluate_skip("") == Visibility::visible);
    CHECK(evaluate_skip("false") == Visibility::invalid_rule);
    CHECK(evaluate_skip("D:\\Music") == Visibility::invalid_rule);
    auto cfg = settings();
    auto track = playing("A \"quoted\" title");
    track.state = "Custom text";
    track.quality = "FLAC";
    const auto view = make_activity_view(track, cfg, "https://example/cover.jpg");
    const auto payload = activity_json(view);
    CHECK(view.name == "Artist");
    CHECK(view.state == "Custom text");
    CHECK(view.coverText == "Album | FLAC");
    CHECK(payload.find("\"type\":2") != std::string::npos);
    CHECK(payload.find("\"status_display_type\":0") != std::string::npos);
    CHECK(payload.find("small_image") == std::string::npos);
    CHECK(payload.find("small_text") == std::string::npos);
    CHECK(payload.find("\\\"quoted\\\"") != std::string::npos);
    CHECK(payload == activity_json(make_activity_view(track, cfg, "https://example/cover.jpg")));
    track.paused = true;
    CHECK(make_activity_view(track, cfg).details == track.details);
    CHECK(activity_json(make_activity_view(track, cfg)).find("timestamps") == std::string::npos);
    cfg.pauseMode = pause_clear;
    CHECK(activity_json(make_activity_view(track, cfg)).empty());
    track.paused = false;
    track.artist.clear();
    CHECK(make_activity_view(track, cfg).name == "Music");
    cfg.showArt = false;
    CHECK(make_activity_view(track, cfg, "https://example/cover.jpg").image == "cover");
    track.visibility = Visibility::excluded;
    CHECK(activity_json(make_activity_view(track, cfg)).empty());
    const std::string clipped = sanitize_field(std::string(127, 'a') + "é");
    CHECK(clipped == std::string(127, 'a'));
}

class FakeTransport : public PresenceTransport {
public:
    struct Write { std::string app, activity; };
    bool connect(const char* app) override {
        std::lock_guard<std::mutex> lock(mutex);
        currentApp = app;
        isConnected = true;
        return true;
    }
    void close() override { std::lock_guard<std::mutex> lock(mutex); isConnected = false; }
    bool connected() const override { std::lock_guard<std::mutex> lock(mutex); return isConnected; }
    bool set_activity(const std::string& activity) override {
        std::lock_guard<std::mutex> lock(mutex);
        if (!isConnected) return false;
        writes.push_back({currentApp, activity});
        changed.notify_all();
        return true;
    }
    bool poll() override {
        std::lock_guard<std::mutex> lock(mutex);
        ++polls;
        changed.notify_all();
        return isConnected;
    }
    void disconnect() { close(); }
    bool wait(size_t count, std::chrono::milliseconds timeout = 2s) {
        std::unique_lock<std::mutex> lock(mutex);
        return changed.wait_for(lock, timeout, [&] { return writes.size() >= count; });
    }
    bool wait_activity(const std::string& activity, std::chrono::milliseconds timeout = 2s) {
        std::unique_lock<std::mutex> lock(mutex);
        return changed.wait_for(lock, timeout, [&] { return !writes.empty() && writes.back().activity == activity; });
    }
    void wait_polls(size_t count) {
        std::unique_lock<std::mutex> lock(mutex);
        CHECK(changed.wait_for(lock, 2s, [&] { return polls >= count; }));
    }
    std::vector<Write> copy() const { std::lock_guard<std::mutex> lock(mutex); return writes; }
private:
    mutable std::mutex mutex;
    std::condition_variable changed;
    bool isConnected = false;
    size_t polls = 0;
    std::string currentApp;
    std::vector<Write> writes;
};

class ArtworkGate {
public:
    std::string lookup(const Snapshot& track, const PresenceWorker::Cancelled& cancelled) {
        std::unique_lock<std::mutex> lock(mutex);
        ++requests[track.title];
        changed.notify_all();
        while (results.count(track.title) == 0 && !cancelled()) changed.wait_for(lock, 5ms);
        // Deliberately return a URL even on cancellation to exercise stale-result rejection.
        return cancelled() ? "https://example/STALE.jpg" : results.at(track.title);
    }
    void complete(const char* title, const char* url) {
        std::lock_guard<std::mutex> lock(mutex);
        results[title] = url;
        changed.notify_all();
    }
    void wait(const char* title, unsigned count = 1) {
        std::unique_lock<std::mutex> lock(mutex);
        CHECK(changed.wait_for(lock, 2s, [&] { return requests[title] >= count; }));
    }
private:
    std::mutex mutex;
    std::condition_variable changed;
    std::map<std::string, unsigned> requests;
    std::map<std::string, std::string> results;
};

void artwork_transitions() {
    FakeTransport transport;
    ArtworkGate art;
    art.complete("Old", "https://example/old.jpg");
    PresenceWorker worker(transport, [&](const Snapshot& track, const PresenceWorker::Cancelled& cancelled) {
        return art.lookup(track, cancelled);
    }, {}, {10ms, 30ms, 5ms, 500ms});
    worker.start();
    auto cfg = settings();
    worker.post(playing("Old"), cfg);
    CHECK(transport.wait_activity(activity_json(make_activity_view(playing("Old"), cfg, "https://example/old.jpg"))));
    auto count = transport.copy().size();

    worker.post(playing("New"), cfg);
    art.wait("New");
    CHECK(!transport.wait(count + 1, 80ms)); // Old title and cover stay together while loading.
    art.complete("New", "https://example/new.jpg");
    CHECK(transport.wait_activity(activity_json(make_activity_view(playing("New"), cfg, "https://example/new.jpg"))));
    CHECK(transport.copy().size() == ++count); // Metadata and cover arrive in one update.

    worker.post(playing("Missing"), cfg);
    art.wait("Missing");
    CHECK(!transport.wait(count + 1, 50ms));
    art.complete("Missing", "");
    CHECK(transport.wait_activity(activity_json(make_activity_view(playing("Missing"), cfg)), 300ms));
    CHECK(transport.copy().size() == ++count); // A miss releases immediately, without waiting for the deadline.

    worker.post(playing("Slow"), cfg);
    art.wait("Slow");
    CHECK(!transport.wait(count + 1, 80ms));
    CHECK(transport.wait_activity(activity_json(make_activity_view(playing("Slow"), cfg)), 1s));
    CHECK(transport.copy().size() == ++count); // A stalled request eventually falls back.
    auto paused = playing("Slow");
    paused.paused = true;
    worker.post(paused, cfg);
    CHECK(transport.wait_activity(activity_json(make_activity_view(paused, cfg)), 200ms));
    CHECK(transport.copy().size() == ++count); // Updates to the published track do not wait again.
    art.complete("Slow", "https://example/late.jpg");
    CHECK(transport.wait_activity(activity_json(make_activity_view(paused, cfg, "https://example/late.jpg"))));
    CHECK(transport.copy().size() == ++count);

    worker.post(playing("Skipped"), cfg);
    art.wait("Skipped");
    worker.post(playing("Latest"), cfg);
    art.wait("Latest");
    CHECK(!transport.wait(count + 1, 80ms));
    art.complete("Latest", "https://example/latest.jpg");
    CHECK(transport.wait_activity(activity_json(make_activity_view(playing("Latest"), cfg, "https://example/latest.jpg"))));
    CHECK(transport.copy().size() == ++count);
    for (const auto& write : transport.copy()) {
        CHECK(!write.activity.empty()); // No clear between eligible tracks.
        CHECK(write.activity.find("Skipped") == std::string::npos);
        CHECK(write.activity.find("STALE") == std::string::npos);
    }

    cfg.showArt = false;
    worker.post(playing("Offline"), cfg);
    CHECK(transport.wait_activity(activity_json(make_activity_view(playing("Offline"), cfg)), 200ms));
    worker.stop();
}

void clearing_during_transition() {
    FakeTransport transport;
    ArtworkGate art;
    art.complete("Old", "https://example/old.jpg");
    PresenceWorker worker(transport, [&](const Snapshot& track, const PresenceWorker::Cancelled& cancelled) {
        return art.lookup(track, cancelled);
    }, {}, {10ms, 30ms, 5ms, 5s});
    worker.start();
    const auto cfg = settings();
    unsigned pendingRequests = 0;
    for (const auto reason : {Visibility::stopped, Visibility::excluded, Visibility::skip,
                              Visibility::paused, Visibility::disabled}) {
        worker.post(playing("Old"), cfg);
        CHECK(transport.wait_activity(activity_json(make_activity_view(playing("Old"), cfg, "https://example/old.jpg"))));
        const auto count = transport.copy().size();
        worker.post(playing("Pending"), cfg);
        art.wait("Pending", ++pendingRequests);
        CHECK(!transport.wait(count + 1, 30ms));
        auto hidden = playing("Private");
        auto hiddenSettings = cfg;
        if (reason == Visibility::paused) {
            hidden.paused = true;
            hiddenSettings.pauseMode = pause_clear;
        } else if (reason == Visibility::disabled) {
            hiddenSettings.enabled = false;
        } else {
            hidden.visibility = reason;
            hidden.active = false;
        }
        worker.post(hidden, hiddenSettings);
        CHECK(transport.wait(count + 1, 200ms));
        CHECK(transport.copy().back().activity.empty());
        CHECK(!transport.wait(count + 2, 50ms)); // A cancelled lookup cannot restore any activity.
    }
    for (const auto& write : transport.copy()) {
        CHECK(write.activity.find("Private") == std::string::npos);
        CHECK(write.activity.find("Pending") == std::string::npos);
        CHECK(write.activity.find("STALE") == std::string::npos);
    }
    worker.stop();
}

void clearing_during_artwork() {
    FakeTransport transport;
    std::mutex mutex;
    std::condition_variable gate;
    bool entered = false, release = false, finished = false;
    PresenceWorker worker(transport, [&](const Snapshot&, const PresenceWorker::Cancelled& cancelled) {
        std::unique_lock<std::mutex> lock(mutex);
        entered = true;
        gate.notify_all();
        while (!release && !cancelled()) gate.wait_for(lock, 10ms);
        finished = true;
        gate.notify_all();
        // A deliberately uncooperative provider returns a stale URL after cancellation.
        return "https://example/STALE.jpg";
    }, {}, {5s, 30ms, 5ms});
    worker.start();
    auto cfg = settings();
    worker.post(playing(), cfg);
    CHECK(transport.wait(1)); // Metadata publishes before the cover is available.
    {
        std::unique_lock<std::mutex> lock(mutex);
        CHECK(gate.wait_for(lock, 2s, [&] { return entered; }));
    }
    auto blocked = playing("Private");
    blocked.active = false;
    blocked.visibility = Visibility::excluded;
    worker.post(blocked, cfg);
    CHECK(transport.wait(2, 300ms)); // Must bypass the five-second normal update interval.
    CHECK(transport.copy().back().activity.empty());
    {
        std::unique_lock<std::mutex> lock(mutex);
        CHECK(gate.wait_for(lock, 2s, [&] { return finished; }));
    }
    transport.wait_polls(5);
    const auto writes = transport.copy();
    CHECK(writes.size() == 2);
    for (const auto& write : writes) CHECK(write.activity.find("STALE") == std::string::npos);
    CHECK(worker.artwork_for(playing()).empty());
    worker.stop();
}

void worker_transitions() {
    FakeTransport transport;
    std::atomic<unsigned> lookups{0};
    PresenceWorker worker(transport, [&](const Snapshot&, const PresenceWorker::Cancelled&) {
        ++lookups;
        return std::string();
    }, {}, {20ms, 30ms, 5ms});
    worker.start();
    auto cfg = settings();
    auto track = playing();
    cfg.showArt = false;
    worker.post(track, cfg);
    CHECK(transport.wait(1));
    transport.wait_polls(5);
    CHECK(transport.copy().size() == 1); // Stable timestamps are not periodically resent.
    CHECK(lookups == 0);
    cfg.appId = "234567890123456789";
    worker.post(track, cfg);
    CHECK(transport.wait(3));
    auto writes = transport.copy();
    CHECK(writes[1].activity.empty());
    CHECK(writes[2].app == cfg.appId);
    cfg.pauseMode = pause_clear;
    track.paused = true;
    worker.post(track, cfg);
    CHECK(transport.wait(4));
    CHECK(transport.copy().back().activity.empty());
    transport.disconnect();
    worker.post(track, cfg);
    CHECK(!transport.wait(5, 80ms));
    CHECK(transport.copy().size() == 4); // Reconnecting while hidden cannot restore a track.
    track.paused = false;
    worker.post(track, cfg);
    CHECK(transport.wait(5));
    cfg.enabled = false;
    worker.post(track, cfg);
    CHECK(transport.wait(6));
    CHECK(transport.copy().back().activity.empty());
    worker.stop();
}

void rapid_return_to_same_track() {
    FakeTransport transport;
    std::atomic<unsigned> lookups{0};
    std::mutex mutex;
    std::condition_variable changed;
    bool firstStarted = false;
    PresenceWorker worker(transport, [&](const Snapshot&, const PresenceWorker::Cancelled& cancelled) {
        const unsigned request = ++lookups;
        if (request == 1) {
            std::unique_lock<std::mutex> lock(mutex);
            firstStarted = true;
            changed.notify_all();
            while (!cancelled()) changed.wait_for(lock, 5ms);
            return "https://example/STALE.jpg";
        }
        return "https://example/FRESH.jpg";
    }, {}, {10ms, 30ms, 5ms});
    worker.start();
    auto cfg = settings();
    const auto track = playing();
    worker.post(track, cfg);
    CHECK(transport.wait(1));
    {
        std::unique_lock<std::mutex> lock(mutex);
        CHECK(changed.wait_for(lock, 2s, [&] { return firstStarted; }));
    }
    auto blocked = playing();
    blocked.visibility = Visibility::skip;
    blocked.active = false;
    worker.post(blocked, cfg);
    CHECK(transport.wait(2));
    worker.post(track, cfg);
    CHECK(transport.wait(3));
    for (unsigned attempt = 0; attempt < 20 && worker.artwork_for(track).find("FRESH") == std::string::npos; ++attempt) {
        transport.wait_polls(5 + attempt);
    }
    CHECK(worker.artwork_for(track).find("FRESH") != std::string::npos);
    for (const auto& write : transport.copy()) CHECK(write.activity.find("STALE") == std::string::npos);
    CHECK(lookups == 2);
    worker.stop();
}
} // namespace

int main() {
    try {
        filters(); std::cout << "PASS folder rules\n";
        presentation(); std::cout << "PASS activity presentation\n";
        artwork_tests(); std::cout << "PASS artwork matching, fallbacks, Unicode, cache, cancellation, rate limiting\n";
        artwork_transitions(); std::cout << "PASS artwork swap, miss, timeout, rapid skips, offline artwork\n";
        clearing_during_transition(); std::cout << "PASS stop, filters, pause, disable during track transition\n";
        clearing_during_artwork(); std::cout << "PASS clear during artwork / stale result\n";
        worker_transitions(); std::cout << "PASS pause, disable, app ID, reconnect, dedupe\n";
        rapid_return_to_same_track(); std::cout << "PASS allowed -> hidden -> same track\n";
    } catch (const std::exception& error) {
        std::cerr << "FAIL " << error.what() << '\n';
        return 1;
    }
}
