#pragma once

#include <string>
#include <unordered_map>
#include <functional>

namespace dpresence {

// Discord only accepts artwork as a URL, so embedded covers cannot be used
// directly. This looks the release up in public music catalogues and returns a
// link to its cover. Results (including misses) are cached for the session.
class ArtworkCache {
public:
    // Blocking network call - worker thread only. Returns an empty string when
    // no cover was found.
    std::string lookup(const std::string& artist, const std::string& album, const std::string& title,
                       const std::function<bool()>& cancelled);

    void clear();

private:
    std::unordered_map<std::string, std::string> m_cache;
};

} // namespace dpresence
