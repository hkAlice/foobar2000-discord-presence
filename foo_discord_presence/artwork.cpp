#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <winhttp.h>
#include "artwork.h"
#include "version.h"
#include <memory>

#pragma comment(lib, "winhttp.lib")

namespace dpresence {
void log(const char* fmt, ...);
namespace {

constexpr int k_timeoutMs = 3000;
constexpr size_t k_maxResponseBytes = 512 * 1024;
using HttpHandle = std::unique_ptr<void, decltype(&WinHttpCloseHandle)>;

std::wstring widen(const std::string& text) {
    const int needed = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring out(needed, L'\0');
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), out.data(), needed)) return {};
    return out;
}

// WinHTTP follows the Cover Art Archive's redirects to its JSON index.
unsigned http_get(const wchar_t* host, const std::string& pathAndQuery, std::string& body,
              const ArtworkCache::Cancelled& cancelled) {
    body.clear();
    if (cancelled()) return false;
    const HttpHandle session(WinHttpOpen(L"foo_discord_presence/" DPRESENCE_VERSION
        L" (https://github.com/hkAlice/foobar2000-discord-presence)", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0), WinHttpCloseHandle);
    if (!session) return false;
    WinHttpSetTimeouts(session.get(), k_timeoutMs, k_timeoutMs, k_timeoutMs, k_timeoutMs);
    const HttpHandle connection(WinHttpConnect(session.get(), host, INTERNET_DEFAULT_HTTPS_PORT, 0), WinHttpCloseHandle);
    if (!connection || cancelled()) return false;
    const auto path = widen(pathAndQuery);
    if (path.empty()) return false;
    const HttpHandle request(WinHttpOpenRequest(connection.get(), L"GET", path.c_str(), nullptr,
        WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE), WinHttpCloseHandle);
    if (!request || cancelled()) return false;
    if (!WinHttpSendRequest(request.get(), L"Accept: application/json\r\n", static_cast<DWORD>(-1L),
                           WINHTTP_NO_REQUEST_DATA, 0, 0, 0) || cancelled() ||
        !WinHttpReceiveResponse(request.get(), nullptr) || cancelled()) return false;
    DWORD status = 0, statusSize = sizeof(status);
    if (!WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
        WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize, WINHTTP_NO_HEADER_INDEX)) return false;
    if (status != 200) {
        if (status != 404) log("artwork lookup returned HTTP %lu", status);
        return status;
    }
    char chunk[4096];
    while (!cancelled()) {
        DWORD read = 0;
        if (!WinHttpReadData(request.get(), chunk, sizeof(chunk), &read)) return false;
        if (read == 0) return cancelled() ? 0 : 200;
        if (body.size() + read > k_maxResponseBytes) return false;
        body.append(chunk, read);
    }
    return false;
}

} // namespace

ArtworkCache::ArtworkCache() : ArtworkCache(http_get) {}

} // namespace dpresence
