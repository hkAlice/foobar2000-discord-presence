#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "folder_filter.h"
#include <algorithm>
#include <cwctype>

namespace dpresence {
namespace {

std::string trim(const std::string& text) {
    const auto first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    std::string out = text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
    if (out.size() >= 2 && out.front() == '"' && out.back() == '"') {
        out = out.substr(1, out.size() - 2);
    }
    return out;
}

bool starts_with_i(const std::string& text, const char* prefix) {
    for (size_t i = 0; prefix[i]; ++i) {
        if (i >= text.size()) return false;
        char c = text[i];
        if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
        if (c != prefix[i]) return false;
    }
    return true;
}

int hex(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

bool normalize(std::string text, std::wstring& out, bool rule, std::string* problem = nullptr) {
    const auto fail = [problem](const std::string& message) {
        if (problem) *problem = message;
        return false;
    };
    if (rule) text = trim(text);
    if (starts_with_i(text, "file://")) {
        text.erase(0, 7);
        // foobar's file://C:\ form is a raw path; RFC-style slash URLs are escaped.
        const bool escaped = text.find('\\') == std::string::npos;
        if (escaped) {
            std::string decoded;
            for (size_t i = 0; i < text.size(); ++i) {
                if (text[i] == '%') {
                    if (i + 2 >= text.size() || hex(text[i + 1]) < 0 || hex(text[i + 2]) < 0) return fail("Invalid file URL");
                    const char c = static_cast<char>(hex(text[i + 1]) * 16 + hex(text[i + 2]));
                    if (c == 0) return fail("Null in file URL");
                    decoded += c;
                    i += 2;
                } else decoded += text[i];
            }
            text = decoded;
        }
        if (text.size() >= 3 && text[0] == '/' && text[2] == ':') text.erase(0, 1);
        else if (text.size() > 1 && text[1] != ':' && text[0] != '\\') {
            text = "\\\\" + text;
        }
    }
    if (text.empty() || text.find('\0') != std::string::npos) return fail("Empty or null path");
    std::replace(text.begin(), text.end(), '/', '\\');
    if (starts_with_i(text, "\\\\?\\unc\\")) text = "\\\\" + text.substr(8);
    else if (text.rfind("\\\\?\\", 0) == 0) text.erase(0, 4);
    if (text.rfind("\\\\.\\", 0) == 0) return fail("Device path");
    if (text.find_first_of("*?<>|\"") != std::string::npos) return fail("Invalid path character");
    const bool drive = text.size() >= 3 &&
        ((text[0] >= 'A' && text[0] <= 'Z') || (text[0] >= 'a' && text[0] <= 'z')) &&
        text[1] == ':' && text[2] == '\\';
    const bool unc = text.size() > 4 && text.rfind("\\\\", 0) == 0;
    if (!drive && !unc) return fail("Not an absolute Windows path");
    if (text.find(':', drive ? 2 : 0) != std::string::npos) return fail("Unexpected colon");
    if (unc) {
        const size_t share = text.find('\\', 2);
        if (share == std::string::npos || share == 2 || share + 1 >= text.size() || text[share + 1] == '\\') return fail("Incomplete UNC path");
    }
    const int chars = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), nullptr, 0);
    if (chars <= 0) return fail("Invalid UTF-8 path");
    std::wstring wide(chars, L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), wide.data(), chars);
    const DWORD needed = GetFullPathNameW(wide.c_str(), 0, nullptr, nullptr);
    if (needed == 0) return fail("GetFullPathName failed: " + std::to_string(GetLastError()));
    std::wstring full(needed, L'\0');
    const DWORD written = GetFullPathNameW(wide.c_str(), needed, full.data(), nullptr);
    if (written == 0 || written >= needed) return fail("GetFullPathName failed: " + std::to_string(GetLastError()));
    full.resize(written);
    while (full.size() > 3 && full.back() == L'\\') full.pop_back();
    // Win32 may alias trailing dots/spaces to a different directory. Reject
    // ambiguous spellings rather than letting them bypass an exclusion.
    for (size_t end = 0; end <= full.size(); ++end) {
        if (end != full.size() && full[end] != L'\\') continue;
        if (end > 0 && (full[end - 1] == L'.' || full[end - 1] == L' ')) return fail("Path component ends in a dot or space");
    }
    out = std::move(full);
    return true;
}

bool parse(const std::string& list, std::vector<std::wstring>& folders) {
    size_t start = 0;
    do {
        const auto end = list.find('\n', start);
        const auto line = trim(list.substr(start, end == std::string::npos ? end : end - start));
        if (!line.empty()) {
            std::wstring path;
            if (!normalize(line, path, true)) return false;
            folders.push_back(std::move(path));
        }
        if (end == std::string::npos) break;
        start = end + 1;
    } while (start <= list.size());
    return true;
}

bool inside(const std::wstring& path, const std::wstring& folder) {
    if (path.size() < folder.size()) return false;
    if (CompareStringOrdinal(path.data(), static_cast<int>(folder.size()), folder.data(),
                             static_cast<int>(folder.size()), TRUE) != CSTR_EQUAL) return false;
    return path.size() == folder.size() || folder.back() == L'\\' || path[folder.size()] == L'\\';
}

bool matches(const std::wstring& path, const std::vector<std::wstring>& folders) {
    for (const auto& folder : folders) if (inside(path, folder)) return true;
    return false;
}

} // namespace

FolderFilter::FolderFilter(const PresenceSettings& settings) : m_mode(settings.folderMode), m_valid(true) {
    if (m_mode == folders_all) return;
    m_valid = (m_mode == folders_blacklist || m_mode == folders_whitelist) &&
              parse(settings.excludedFolders, m_excluded);
    if (m_mode == folders_whitelist) m_valid = parse(settings.includedFolders, m_included) && m_valid;
}

bool FolderFilter::validate_list(const std::string& folders) {
    std::vector<std::wstring> parsed;
    return parse(folders, parsed);
}

Visibility FolderFilter::evaluate(const std::string& path, std::string* problem) const {
    if (problem) problem->clear();
    if (!m_valid) return Visibility::invalid_rule;
    if (m_mode == folders_all) return Visibility::visible;
    std::wstring normalized;
    if (!normalize(path, normalized, false, problem)) return Visibility::unsupported_path;
    if (matches(normalized, m_excluded)) return Visibility::excluded;
    if (m_mode == folders_whitelist && !matches(normalized, m_included)) return Visibility::not_included;
    return Visibility::visible;
}

} // namespace dpresence
