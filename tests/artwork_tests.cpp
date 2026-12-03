#include "artwork.h"
#include "json_reader.h"
#include <chrono>
#include <stdexcept>
#include <vector>

using namespace dpresence;
using namespace std::chrono_literals;
#define CHECK(condition) do { if (!(condition)) throw std::runtime_error("artwork: " #condition); } while (0)

namespace {
const auto never = [] { return false; };

struct Catalogues {
    struct Request { std::wstring host; std::string path; };
    std::vector<Request> requests;
    std::string appleAlbums = R"({"results":[]})", appleTracks = appleAlbums;
    std::string deezerAlbums = R"({"data":[]})", deezerTracks = deezerAlbums;
    std::string brainz = R"({"release-groups":[]})", groupCover = R"({"images":[]})", releaseCover = groupCover;
    unsigned appleStatus = 200, deezerStatus = 200, brainzStatus = 200, groupStatus = 200;
    std::function<void(const Request&, const ArtworkCache::Cancelled&)> onFetch;

    ArtworkCache cache(std::chrono::milliseconds interval = 0ms) {
        return ArtworkCache([this](const wchar_t* host, const std::string& path, std::string& body,
                                  const ArtworkCache::Cancelled& cancelled) -> unsigned {
            const Request request{host, path};
            requests.push_back(request);
            if (onFetch) onFetch(request, cancelled);
            if (request.host == L"itunes.apple.com") {
                body = path.find("entity=album") != std::string::npos ? appleAlbums : appleTracks;
                return appleStatus;
            }
            if (request.host == L"api.deezer.com") {
                body = path.find("/search/album") == 0 ? deezerAlbums : deezerTracks;
                return deezerStatus;
            }
            if (request.host == L"musicbrainz.org") { body = brainz; return brainzStatus; }
            CHECK(request.host == L"coverartarchive.org");
            if (path.find("/release-group/") == 0) { body = groupCover; return groupStatus; }
            CHECK(path.find("/release/") == 0);
            body = releaseCover;
            return 200;
        }, interval);
    }
    size_t count(const wchar_t* host) const {
        size_t result = 0;
        for (const auto& request : requests) if (request.host == host) ++result;
        return result;
    }
};

const char* groups = R"({"release-groups":[
    {"id":"11111111-1111-1111-1111-111111111111","title":"Hats","artist-credit":[{"artist":{"name":"Wrong artist"}}]},
    {"id":"22222222-2222-2222-2222-222222222222","title":"Hats","artist-credit":[{"name":"The Blue Nile","artist":{"name":"The Blue Nile"}}],
     "releases":[{"id":"33333333-3333-3333-3333-333333333333","title":"Hats"}]}
]})";
const char* covers = R"({"images":[
    {"front":false,"approved":true,"image":"https://example/back.jpg"},
    {"front":true,"approved":false,"image":"https://example/unapproved.jpg"},
    {"front":true,"approved":true,"thumbnails":{"500":"http://archive.org/front-500.jpg"},"image":"https://example/full.jpg"}
]})";

void structured_json() {
    json::Value value;
    // VS 2022's legacy preprocessor mishandles surrogate escapes in raw macro args
    const auto unicode = R"({"artist":"Bj\u00f6rk \u732b \ud83c\udfb5","nested":{"artist":"Other"},"ok":true,"n":-1.25e+3})";
    CHECK(json::parse(unicode, value));
    CHECK(value["artist"].text() == u8"Björk 猫 🎵");
    CHECK(value["nested"]["artist"].text() == "Other");
    CHECK(value["ok"].is_true());
    for (const auto* invalid : {R"({"a":"x","a":"y"})", R"({"a":"\ud800"})", R"({"a":"\udc00"})",
                               R"({"a":"\uZZZZ"})", R"({"a":"\x"})", R"([1,])", R"([01])", R"([1.])",
                               R"({"a":"x"})garbage", R"({"a":"x")"}) {
        CHECK(!json::parse(invalid, value));
    }
    CHECK(!json::parse(std::string(40, '[') + "0" + std::string(40, ']'), value));
    CHECK(!json::parse(std::string(512 * 1024 + 1, ' '), value));
}

void rejects_unrelated_results() {
    Catalogues f;
    f.appleTracks = R"({"results":[
        {"artistName":"Justice","trackName":"D.A.N.C.E","collectionName":"Justice","artworkUrl100":"https://example/justice.jpg"},
        {"artistName":"H.E.R.","trackName":"Best Part","collectionName":"H.E.R.","artworkUrl100":"https://example/her.jpg"}
    ]})";
    f.deezerTracks = R"({"data":[{"artist":{"name":"PARTYNEXTDOOR"},"title":"F o r C e r t a i n","album":{"title":"P4","cover_big":"https://example/p4.jpg"}}]})";
    auto cache = f.cache();
    CHECK(cache.lookup("~senpai vaporwave", "", "D a n c e O f C a t s", never).empty());
    CHECK(cache.lookup("~senpai vaporwave", "", "T i l l T h e E n d", never).empty());
    CHECK(f.requests.size() == 4);
    CHECK(cache.lookup("~senpai vaporwave", "", "D a n c e O f C a t s", never).empty());
    CHECK(f.requests.size() == 4); // Confirmed misses are cached per track.
    CHECK(f.count(L"musicbrainz.org") == 0); // Album lookup requires an album tag.
}

void selects_and_normalizes_matches() {
    Catalogues f;
    f.appleAlbums = R"json({"results":[
        {"artistName":"Other Artist","collectionName":"Hats","artworkUrl100":"https://example/wrong.jpg"},
        {"artistName":"THE BLUE NILE","collectionName":"Hats","artworkUrl100":"https://example/base.jpg"},
        {"artistName":"The Blue Nile","collectionName":"Hats (Deluxe Edition)","artworkUrl100":"https://example/deluxe/100x100bb.jpg"}
    ]})json";
    auto cache = f.cache();
    CHECK(cache.lookup("The Blue Nile", "Hats (Deluxe Edition)", "Track", never) == "https://example/deluxe/512x512bb.jpg");
    CHECK(cache.lookup("The Blue Nile", "Hats (Deluxe Edition)", "Another track", never) == "https://example/deluxe/512x512bb.jpg");
    CHECK(f.requests.size() == 1); // A validated album result is reusable across its tracks.
    CHECK(cache.lookup("the blue nile", u8"Ｈａｔｓ [2019 Remaster]", "Track", never) == "https://example/base.jpg");
    CHECK(cache.lookup("The Blue Nile", "Hats (Live)", "Track", never).empty());

    f.appleAlbums = R"({"results":[{"artistName":"Bj\u00f6rk","collectionName":"De\u0301but","artworkUrl100":"https://example/debut.jpg"}]})";
    CHECK(cache.lookup(u8"Björk", u8"Début", "Track", never) == "https://example/debut.jpg");
    f.appleAlbums = R"({"results":[{"artistName":"!!!","collectionName":"Album","artworkUrl100":"https://example/punctuation.jpg"}]})";
    CHECK(cache.lookup("!!!", "Album", "Track", never) == "https://example/punctuation.jpg");
    CHECK(cache.lookup("???", "Album", "Track", never).empty());
}

void track_fallback_and_cache() {
    Catalogues f;
    f.appleTracks = R"({"results":[{"artistName":"The Blue Nile","trackName":"Seven A.M.","collectionName":"Different Album","artworkUrl100":"https://example/compilation.jpg"}]})";
    f.deezerTracks = R"({"data":[{"artist":{"name":"The Blue Nile"},"title":"Seven AM","album":{"title":"Hats","cover_medium":"https://example/correct.jpg"}}]})";
    auto cache = f.cache();
    CHECK(cache.lookup("The Blue Nile", "Hats (Remastered)", "Seven A.M.", never) == "https://example/correct.jpg");
    CHECK(f.requests.size() == 4);
    CHECK(f.count(L"musicbrainz.org") == 0);
    CHECK(cache.lookup("The Blue Nile", "Hats (Remastered)", "Missing", never).empty());
    const auto afterMiss = f.requests.size();
    CHECK(cache.lookup("The Blue Nile", "Hats (Remastered)", "Missing", never).empty());
    CHECK(f.requests.size() == afterMiss);
    CHECK(cache.lookup("The Blue Nile", "Hats (Remastered)", "Seven A.M.", never) == "https://example/correct.jpg");
    CHECK(f.requests.size() == afterMiss);
    // The failed album query must not prevent searching a different track from it.
    f.appleTracks = R"({"results":[{"artistName":"The Blue Nile","trackName":"Headlights","collectionName":"Hats","artworkUrl100":"https://example/headlights.jpg"}]})";
    CHECK(cache.lookup("The Blue Nile", "Hats (Remastered)", "Headlights", never) == "https://example/headlights.jpg");
    CHECK(f.requests.size() == afterMiss + 1);
}

void rejects_wrong_metadata_and_bad_json() {
    Catalogues f;
    f.appleAlbums = R"({"results":[{"artistName":"Queens of the Stone Age","collectionName":"Album","artworkUrl100":"https://example/wrong.jpg"}]})";
    f.deezerAlbums = R"({"data":[{"title":"Album","nested":{"artist":{"name":"Queen"}},"cover_big":"https://example/nested.jpg"}]})";
    f.appleTracks = R"({"results":[{"artistName":"Queen","trackName":"Other Song","collectionName":"Album","artworkUrl100":"https://example/wrong-track.jpg"}]})";
    auto cache = f.cache();
    CHECK(cache.lookup("Queen", "Album", "Song", never).empty());
    f.appleAlbums = R"({"results":[{"artistName":"Artist","collectionName":"Album","artworkUrl100":"https://example/truncated.jpg"}])";
    CHECK(cache.lookup("Artist", "Album", "Song", never).empty());
    f.appleAlbums = R"({"results":[{"artistName":"Artist","collectionName":"Album","artworkUrl100":"https://example/recovered.jpg"}]})";
    CHECK(cache.lookup("Artist", "Album", "Song", never) == "https://example/recovered.jpg");
    // Invalid URLs and missing identity metadata are not artwork matches.
    f.appleAlbums = R"({"results":[{"artistName":"URL Artist","collectionName":"Album","artworkUrl100":"file:///cover.jpg"},{"artworkUrl100":"https://example/no-identity.jpg"}]})";
    CHECK(cache.lookup("URL Artist", "Album", "Song", never).empty());
    const auto count = f.requests.size();
    CHECK(cache.lookup("", "Album", "Song", never).empty());
    CHECK(cache.lookup("Artist", "", "", never).empty());
    CHECK(f.requests.size() == count);
}

void musicbrainz_and_release_fallback() {
    Catalogues f;
    f.brainz = groups;
    f.groupCover = covers;
    auto cache = f.cache();
    CHECK(cache.lookup("The Blue Nile", "Hats", "Track", never) == "https://archive.org/front-500.jpg");
    CHECK(f.count(L"musicbrainz.org") == 1);
    CHECK(f.count(L"coverartarchive.org") == 1);
    CHECK(f.requests.back().path == "/release-group/22222222-2222-2222-2222-222222222222");
    const auto count = f.requests.size();
    CHECK(cache.lookup("The Blue Nile", "Hats", "Another track", never) == "https://archive.org/front-500.jpg");
    CHECK(f.requests.size() == count);
    cache.clear();
    f.groupStatus = 404;
    f.releaseCover = covers;
    CHECK(cache.lookup("The Blue Nile", "Hats", "Track", never) == "https://archive.org/front-500.jpg");
    CHECK(f.requests.back().path == "/release/33333333-3333-3333-3333-333333333333");

    Catalogues malformed;
    malformed.brainz = R"({"release-groups":[{"id":"../../invalid","title":"Hats","artist-credit":[{"artist":{"name":"The Blue Nile"}}]}]})";
    auto invalid = malformed.cache();
    CHECK(invalid.lookup("The Blue Nile", "Hats", "Track", never).empty());
    CHECK(malformed.count(L"coverartarchive.org") == 0);
}

void cancellation_and_transient_errors() {
    Catalogues f;
    bool cancelled = true;
    auto cache = f.cache();
    const auto stop = [&] { return cancelled; };
    CHECK(cache.lookup("The Blue Nile", "Hats", "Track", stop).empty());
    CHECK(f.requests.empty());
    cancelled = false;
    f.brainz = groups;
    f.groupCover = covers;
    f.onFetch = [&](const auto& request, const auto&) { if (request.host == L"musicbrainz.org") cancelled = true; };
    CHECK(cache.lookup("The Blue Nile", "Hats", "Track", stop).empty());
    CHECK(f.count(L"coverartarchive.org") == 0);
    f.onFetch = {};
    cancelled = false;
    CHECK(cache.lookup("The Blue Nile", "Hats", "Track", stop) == "https://archive.org/front-500.jpg");
    CHECK(f.count(L"musicbrainz.org") == 2); // Cancelled work was not cached.

    Catalogues outage;
    outage.appleStatus = 503;
    auto retry = outage.cache();
    CHECK(retry.lookup("Artist", "Album", "Track", never).empty());
    outage.appleStatus = 200;
    outage.appleAlbums = R"({"results":[{"artistName":"Artist","collectionName":"Album","artworkUrl100":"https://example/restored.jpg"}]})";
    CHECK(retry.lookup("Artist", "Album", "Track", never) == "https://example/restored.jpg");

    Catalogues escaped;
    auto literal = escaped.cache();
    CHECK(literal.lookup("~Artist & Friend", "A/B \"Album\"", "Track", never).empty());
    CHECK(escaped.requests.front().path.find("%26") != std::string::npos);
    const auto& query = escaped.requests.back().path;
    CHECK(query.find("%5C~Artist") != std::string::npos); // Lucene escaping precedes URL encoding.
    CHECK(query.find("%5C%2F") != std::string::npos);
    CHECK(query.find("%5C%22") != std::string::npos);
}

void musicbrainz_rate_limit() {
    using Clock = std::chrono::steady_clock;
    Catalogues f;
    std::vector<Clock::time_point> calls;
    f.onFetch = [&](const auto& request, const auto&) { if (request.host == L"musicbrainz.org") calls.push_back(Clock::now()); };
    auto cache = f.cache(75ms);
    CHECK(cache.lookup("Artist", "First Album", "", never).empty());
    CHECK(cache.lookup("Artist", "Second Album", "", never).empty());
    CHECK(calls.size() == 2);
    CHECK(calls[1] - calls[0] >= 75ms);
    const auto start = Clock::now();
    CHECK(cache.lookup("Artist", "Third Album", "", [&] { return Clock::now() - start >= 10ms; }).empty());
    CHECK(calls.size() == 2); // Cancellation interrupts the rate-limit wait.
    CHECK(cache.lookup("Artist", "Third Album", "", never).empty());
    CHECK(calls.size() == 3);
}
} // namespace

void artwork_tests() {
    structured_json();
    rejects_unrelated_results();
    selects_and_normalizes_matches();
    track_fallback_and_cache();
    rejects_wrong_metadata_and_bad_json();
    musicbrainz_and_release_fallback();
    cancellation_and_transient_errors();
    musicbrainz_rate_limit();
}
