#pragma once

#include <string>
#include <unordered_map>
#include <functional>
#include <chrono>

namespace dpresence {

// Discord only accepts artwork as a URL, so embedded covers cannot be used
// directly. This looks the release up in public music catalogues and returns a
// link to its cover. Results (including misses) are cached for the session
class ArtworkCache {
public:
    using Cancelled = std::function<bool()>;
    // HTTP status, or zero for transport errors/cancellation
    using Fetch = std::function<unsigned(const wchar_t*, const std::string&, std::string&, const Cancelled&)>;
    ArtworkCache();
    explicit ArtworkCache(Fetch fetch, std::chrono::milliseconds musicBrainzInterval = std::chrono::seconds(1));
    // Blocking network call, returns an empty string when no cover was found
    std::string lookup(const std::string& artist, const std::string& album, const std::string& title,
                       const Cancelled& cancelled);

    void clear();

private:
    Fetch m_fetch;
    std::chrono::milliseconds m_musicBrainzInterval;
    std::chrono::steady_clock::time_point m_lastMusicBrainz{};
    std::unordered_map<std::string, std::string> m_cache;
};

} // namespace dpresence
