#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "artwork.h"
#include "json_reader.h"
#include <algorithm>
#include <thread>
#include <utility>

#pragma comment(lib, "normaliz.lib")

namespace dpresence {
namespace {

using Get = std::function<bool(const wchar_t*, const std::string&, json::Value&)>;

std::wstring match_key(const std::string& text) {
    if (text.empty() || text.size() > 4096) return {};
    const int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), nullptr, 0);
    if (count <= 0) return {};
    std::wstring wide(count, L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), wide.data(), count);
    const int needed = NormalizeString(NormalizationKC, wide.data(), count, nullptr, 0);
    if (needed <= 0) return {};
    std::wstring normalized(needed, L'\0');
    const int written = NormalizeString(NormalizationKC, wide.data(), count, normalized.data(), needed);
    if (written <= 0) return {};
    normalized.resize(written);
    std::wstring lower(written, L'\0');
    if (!LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_LOWERCASE, normalized.data(), written,
                      lower.data(), written, nullptr, nullptr, 0)) return {};
    std::vector<WORD> types(lower.size());
    if (!GetStringTypeW(CT_CTYPE1, lower.data(), written, types.data())) return {};
    std::wstring compact, punctuationOnly;
    for (size_t i = 0; i < lower.size(); ++i) {
        if (types[i] & (C1_SPACE | C1_CNTRL)) continue;
        punctuationOnly += lower[i];
        if (!(types[i] & C1_PUNCT)) compact += lower[i];
    }
    // Artists such as !!! have meaningful names made entirely of punctuation.
    return compact.empty() ? punctuationOnly : compact;
}

bool same_name(const std::string& a, const std::string& b) {
    const auto key = match_key(a);
    return !key.empty() && key == match_key(b);
}

bool edition_suffix(std::wstring key) {
    const auto year = [](const std::wstring& value) {
        return value.size() == 4 && value[0] >= L'1' && value[0] <= L'2' &&
            std::all_of(value.begin(), value.end(), [](wchar_t c) { return c >= L'0' && c <= L'9'; });
    };
    if (key.size() > 4 && year(key.substr(0, 4))) key.erase(0, 4);
    if (key.size() > 4 && year(key.substr(key.size() - 4))) key.resize(key.size() - 4);
    return key == L"deluxe" || key == L"deluxeedition" || key == L"expanded" ||
        key == L"expandededition" || key == L"remaster" || key == L"remastered" ||
        key == L"remasterededition";
}

std::string without_edition(std::string text) {
    for (unsigned i = 0; i < 3; ++i) {
        const size_t end = text.find_last_not_of(" \t\r\n");
        if (end == std::string::npos) return {};
        text.resize(end + 1);
        size_t start = std::string::npos;
        std::string suffix;
        if (text.back() == ')' || text.back() == ']') {
            start = text.rfind(text.back() == ')' ? '(' : '[');
            if (start != std::string::npos) suffix = text.substr(start + 1, end - start - 1);
        } else {
            start = text.rfind(" - ");
            if (start != std::string::npos) suffix = text.substr(start + 3);
        }
        if (start == std::string::npos || !edition_suffix(match_key(suffix))) break;
        text.resize(start);
    }
    return text;
}

int title_score(const std::string& expected, const std::string& actual) {
    if (same_name(expected, actual)) return 2;
    return same_name(without_edition(expected), without_edition(actual)) ? 1 : 0;
}

std::string url_encode(const std::string& text) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (const unsigned char c : text) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
            c == '-' || c == '_' || c == '.' || c == '~') out += static_cast<char>(c);
        else {
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 0xf];
        }
    }
    return out;
}

std::string image_url(std::string url) {
    if (url.rfind("http://", 0) == 0) url.replace(0, 7, "https://");
    if (url.rfind("https://", 0) != 0 || url.size() <= 8 || url.size() > 2048) return {};
    if (url[8] == '/' || url.find_first_of("\\@") != std::string::npos) return {};
    for (const unsigned char c : url) if (c <= 0x20 || c == 0x7f) return {};
    return url;
}

std::string catalogue(const Get& get, bool itunes, bool albumSearch, const std::string& artist,
                      const std::string& album, const std::string& title) {
    const auto terms = artist + " " + (albumSearch ? album : title);
    const auto path = itunes ? "/search?media=music&limit=5&entity=" + std::string(albumSearch ? "album" : "song") +
                                "&term=" + url_encode(terms)
                            : std::string(albumSearch ? "/search/album" : "/search/track") + "?limit=5&q=" + url_encode(terms);
    json::Value doc;
    if (!get(itunes ? L"itunes.apple.com" : L"api.deezer.com", path, doc)) return {};
    if (doc["error"].type != json::Value::Type::null) return {};
    std::string best;
    int bestScore = 0;
    for (const auto& item : doc[itunes ? "results" : "data"].array) {
        const auto foundArtist = itunes ? item["artistName"].text() : item["artist"]["name"].text();
        const auto foundAlbum = itunes ? item["collectionName"].text() : (albumSearch ? item["title"].text() : item["album"]["title"].text());
        const auto foundTitle = itunes ? item["trackName"].text() : item["title"].text();
        if (!same_name(artist, foundArtist)) continue;
        const int releaseScore = album.empty() ? 0 : title_score(album, foundAlbum);
        // A known album must also agree: the same song on a compilation has a different cover.
        if (!album.empty() && releaseScore == 0) continue;
        const int trackScore = albumSearch ? 0 : title_score(title, foundTitle);
        if (!albumSearch && trackScore == 0) continue;
        auto url = itunes ? image_url(item["artworkUrl100"].text()) :
            image_url((albumSearch ? item : item["album"])["cover_big"].text());
        if (url.empty() && !itunes) url = image_url((albumSearch ? item : item["album"])["cover_medium"].text());
        if (url.empty()) continue;
        if (itunes) {
            const auto size = url.rfind("100x100bb");
            if (size != std::string::npos) url.replace(size, 9, "512x512bb");
        }
        const int score = releaseScore * 3 + trackScore;
        if (score > bestScore) { bestScore = score; best = std::move(url); }
    }
    return best;
}

std::string lucene_phrase(const std::string& text) {
    std::string out = "\"";
    for (const char c : text) {
        if (std::string("+-!(){}[]^\"~*?:\\/&|").find(c) != std::string::npos) out += '\\';
        out += c;
    }
    return out + '"';
}

bool valid_mbid(const std::string& id) {
    if (id.size() != 36) return false;
    for (size_t i = 0; i < id.size(); ++i) {
        if (i == 8 || i == 13 || i == 18 || i == 23) { if (id[i] != '-') return false; }
        else if (!((id[i] >= '0' && id[i] <= '9') || (id[i] >= 'a' && id[i] <= 'f'))) return false;
    }
    return true;
}

std::string front_cover(const Get& get, const std::string& path) {
    json::Value doc;
    if (!get(L"coverartarchive.org", path, doc)) return {};
    for (const auto& image : doc["images"].array) {
        if (!image["front"].is_true() || !image["approved"].is_true()) continue;
        auto url = image_url(image["thumbnails"]["500"].text());
        if (url.empty()) url = image_url(image["thumbnails"]["250"].text());
        if (url.empty()) url = image_url(image["image"].text());
        if (!url.empty()) return url;
    }
    return {};
}

std::string musicbrainz(const Get& get, const std::string& artist, const std::string& album) {
    const auto query = "artist:" + lucene_phrase(artist) + " AND releasegroup:" + lucene_phrase(without_edition(album));
    json::Value doc;
    if (!get(L"musicbrainz.org", "/ws/2/release-group/?fmt=json&limit=5&query=" + url_encode(query), doc)) return {};
    std::vector<std::pair<int, const json::Value*>> matches;
    for (const auto& group : doc["release-groups"].array) {
        std::string credit;
        for (const auto& name : group["artist-credit"].array) {
            auto part = name["name"].text();
            if (part.empty()) part = name["artist"]["name"].text();
            credit += part + name["joinphrase"].text();
        }
        const int score = title_score(album, group["title"].text());
        if (score && same_name(artist, credit) && valid_mbid(group["id"].text())) matches.emplace_back(score, &group);
    }
    std::stable_sort(matches.begin(), matches.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    unsigned requests = 0;
    for (const auto& match : matches) {
        const auto& group = *match.second;
        if (++requests > 3) break;
        auto url = front_cover(get, "/release-group/" + group["id"].text());
        if (!url.empty()) return url;
        // Some groups have release artwork without a chosen group image.
        for (const auto& release : group["releases"].array) {
            if (!valid_mbid(release["id"].text()) || !title_score(album, release["title"].text())) continue;
            if (++requests > 3) return {};
            url = front_cover(get, "/release/" + release["id"].text());
            if (!url.empty()) return url;
        }
    }
    return {};
}

std::string cache_key(const char* stage, const std::string& artist, const std::string& album, const std::string& title = {}) {
    return std::string(stage) + '\0' + artist + '\0' + album + '\0' + title;
}

} // namespace

ArtworkCache::ArtworkCache(Fetch fetch, std::chrono::milliseconds musicBrainzInterval)
    : m_fetch(std::move(fetch)), m_musicBrainzInterval(musicBrainzInterval) {}

void ArtworkCache::clear() { m_cache.clear(); }

std::string ArtworkCache::lookup(const std::string& artist, const std::string& album,
                               const std::string& title, const Cancelled& cancelled) {
    using Clock = std::chrono::steady_clock;
    const auto deadline = Clock::now() + std::chrono::seconds(12);
    const Cancelled stop = [&] { return cancelled() || Clock::now() >= deadline; };
    if (stop() || match_key(artist).empty() || (match_key(album).empty() && match_key(title).empty())) return {};
    bool unavailable = false;
    const Get get = [&](const wchar_t* host, const std::string& path, json::Value& doc) {
        if (stop()) return false;
        if (std::wstring(host) == L"musicbrainz.org") {
            while (m_lastMusicBrainz != Clock::time_point{} && Clock::now() - m_lastMusicBrainz < m_musicBrainzInterval) {
                if (stop()) return false;
                std::this_thread::sleep_for(std::chrono::milliseconds(25));
            }
            m_lastMusicBrainz = Clock::now();
        }
        std::string body;
        if (stop()) return false;
        const unsigned status = m_fetch(host, path, body, stop);
        if (stop()) return false;
        if (status == 404) { doc = {}; return true; }
        const std::wstring service(host);
        const char* field = service == L"itunes.apple.com" ? "results" : service == L"api.deezer.com" ? "data" :
                            service == L"musicbrainz.org" ? "release-groups" : "images";
        const bool ok = status == 200 && json::parse(body, doc) && doc.type == json::Value::Type::object &&
            doc["error"].type == json::Value::Type::null && doc[field].type == json::Value::Type::array;
        if (!ok) unavailable = true;
        return ok;
    };
    const auto cached = [&](const std::string& key, const std::function<std::string()>& search) {
        const auto found = m_cache.find(key);
        if (found != m_cache.end()) return found->second;
        unavailable = false;
        auto url = search();
        // Do not turn a temporary outage or malformed response into a cached miss.
        if (!stop() && (!url.empty() || !unavailable)) m_cache.emplace(key, url);
        return url;
    };
    const auto mbKey = cache_key("musicbrainz", artist, album);
    const auto known = m_cache.find(mbKey);
    if (known != m_cache.end() && !known->second.empty()) return stop() ? std::string() : known->second;
    std::string url;
    if (!album.empty()) {
        url = cached(cache_key("album", artist, album), [&] {
            auto result = catalogue(get, true, true, artist, album, title);
            return result.empty() ? catalogue(get, false, true, artist, album, title) : result;
        });
    }
    if (url.empty() && !title.empty() && !stop()) {
        url = cached(cache_key("track", artist, album, title), [&] {
            auto result = catalogue(get, true, false, artist, album, title);
            return result.empty() ? catalogue(get, false, false, artist, album, title) : result;
        });
    }
    if (url.empty() && !album.empty() && !stop()) {
        url = cached(mbKey, [&] { return musicbrainz(get, artist, album); });
    }
    return stop() ? std::string() : url;
}

} // namespace dpresence
