#include "stdafx.h"
#include "artwork.h"
#include "config.h"
#include "json.h"

#include <winhttp.h>
#pragma comment(lib, "winhttp.lib")

namespace dpresence {

namespace {

constexpr DWORD k_timeoutMs = 8000;
constexpr size_t k_maxResponseBytes = 512 * 1024;

std::string to_lower(const std::string& text) {
    std::string out = text;
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    }
    return out;
}

std::string url_encode(const std::string& text) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (const unsigned char c : text) {
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out += static_cast<char>(c);
        } else if (c == ' ') {
            out += '+';
        } else {
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 0x0f];
        }
    }
    return out;
}

std::wstring widen(const std::string& text) {
    if (text.empty()) return std::wstring();
    const int needed = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, nullptr, 0);
    if (needed <= 0) return std::wstring();
    std::wstring out(static_cast<size_t>(needed - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, &out[0], needed);
    return out;
}

// Plain HTTPS GET. Returns false on any transport error or non-200 status.
bool http_get(const wchar_t* host, const std::string& pathAndQuery, std::string& body) {
    body.clear();

    const HINTERNET session = WinHttpOpen(L"foo_discord_presence/1.0",
                                          WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                          WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (session == nullptr) return false;

    WinHttpSetTimeouts(session, k_timeoutMs, k_timeoutMs, k_timeoutMs, k_timeoutMs);

    bool ok = false;
    const HINTERNET connection = WinHttpConnect(session, host, INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (connection != nullptr) {
        const std::wstring path = widen(pathAndQuery);
        const HINTERNET request = WinHttpOpenRequest(connection, L"GET", path.c_str(), nullptr,
                                                     WINHTTP_NO_REFERER,
                                                     WINHTTP_DEFAULT_ACCEPT_TYPES,
                                                     WINHTTP_FLAG_SECURE);
        if (request != nullptr) {
            if (WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                                   WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
                WinHttpReceiveResponse(request, nullptr)) {

                DWORD status = 0;
                DWORD statusSize = sizeof(status);
                WinHttpQueryHeaders(request,
                                    WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                    WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize,
                                    WINHTTP_NO_HEADER_INDEX);

                if (status == 200) {
                    char chunk[4096];
                    DWORD read = 0;
                    while (WinHttpReadData(request, chunk, sizeof(chunk), &read) && read > 0) {
                        body.append(chunk, read);
                        if (body.size() > k_maxResponseBytes) break;
                    }
                    ok = true;
                } else {
                    log("artwork lookup returned HTTP %lu", status);
                }
            }
            WinHttpCloseHandle(request);
        }
        WinHttpCloseHandle(connection);
    }

    WinHttpCloseHandle(session);
    return ok;
}

// iTunes hands back a 100px thumbnail URL; the size is just a path segment.
std::string upscale_itunes(std::string url) {
    const size_t pos = url.rfind("100x100bb");
    if (pos != std::string::npos) url.replace(pos, 9, "512x512bb");
    return url;
}

std::string lookup_itunes(const std::string& terms, bool albumSearch) {
    const std::string path = "/search?media=music&limit=1&entity=" +
                             std::string(albumSearch ? "album" : "song") +
                             "&term=" + url_encode(terms);

    std::string body;
    if (!http_get(L"itunes.apple.com", path, body)) return std::string();

    std::string url;
    if (!json::find_string(body, "artworkUrl100", url)) return std::string();
    return upscale_itunes(url);
}

std::string lookup_deezer(const std::string& terms, bool albumSearch) {
    const std::string path = std::string(albumSearch ? "/search/album" : "/search/track") +
                             "?limit=1&q=" + url_encode(terms);

    std::string body;
    if (!http_get(L"api.deezer.com", path, body)) return std::string();

    std::string url;
    if (json::find_string(body, "cover_big", url)) return url;
    if (json::find_string(body, "cover_medium", url)) return url;
    return std::string();
}

} // namespace

void ArtworkCache::clear() {
    m_cache.clear();
}

std::string ArtworkCache::lookup(const std::string& artist, const std::string& album,
                                 const std::string& title, const std::function<bool()>& cancelled) {
    if (cancelled()) return {};
    // Prefer an album search; fall back to the track when the file has no album tag.
    const bool albumSearch = !album.empty();
    const std::string subject = albumSearch ? album : title;
    if (subject.empty()) return std::string();

    const std::string key = to_lower(artist + "\n" + subject);
    const auto cached = m_cache.find(key);
    if (cached != m_cache.end()) return cached->second;

    std::string terms = artist;
    if (!terms.empty()) terms += " ";
    terms += subject;

    std::string url = lookup_itunes(terms, albumSearch);
    if (cancelled()) return {};
    if (url.empty()) url = lookup_deezer(terms, albumSearch);
    if (cancelled()) return {};

    if (url.empty()) {
        log("no cover found for '%s'", terms.c_str());
    } else {
        log("cover for '%s': %s", terms.c_str(), url.c_str());
    }

    m_cache[key] = url;
    return url;
}

} // namespace dpresence
