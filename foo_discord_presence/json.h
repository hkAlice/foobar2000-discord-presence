#pragma once

#include <string>

namespace dpresence {
namespace json {

// Escapes a UTF-8 string for embedding in a JSON string literal.
inline std::string escape(const char* text) {
    std::string out;
    if (text == nullptr) return out;

    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(text); *p != 0; ++p) {
        switch (*p) {
        case '"':  out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (*p < 0x20) {
                char esc[8];
                snprintf(esc, sizeof(esc), "\\u%04x", *p);
                out += esc;
            } else {
                out += static_cast<char>(*p);
            }
        }
    }
    return out;
}

inline std::string quote(const char* text) {
    return "\"" + escape(text) + "\"";
}

inline std::string unescape(const std::string& text) {
    std::string out;
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '\\' || i + 1 >= text.size()) {
            out += text[i];
            continue;
        }
        const char c = text[++i];
        switch (c) {
        case 'n': out += '\n'; break;
        case 'r': out += '\r'; break;
        case 't': out += '\t'; break;
        case 'b': out += '\b'; break;
        case 'f': out += '\f'; break;
        case 'u':
            // The only values read back are catalogue URLs, which are ASCII, so a
            // non-ASCII escape is dropped rather than decoded.
            if (i + 4 < text.size()) {
                const std::string hex = text.substr(i + 1, 4);
                const unsigned long code = strtoul(hex.c_str(), nullptr, 16);
                if (code >= 0x20 && code < 0x7f) out += static_cast<char>(code);
                i += 4;
            }
            break;
        default: out += c; break;
        }
    }
    return out;
}

// Returns the value of the first "key":"value" pair found in a JSON document.
// Deliberately minimal: the artwork lookups only need one URL out of a response
// whose shape is known, so this avoids pulling in a full parser.
inline bool find_string(const std::string& doc, const char* key, std::string& out) {
    const std::string needle = std::string("\"") + key + "\"";

    size_t pos = 0;
    while ((pos = doc.find(needle, pos)) != std::string::npos) {
        size_t i = pos + needle.size();
        while (i < doc.size() && (doc[i] == ' ' || doc[i] == '\t' || doc[i] == '\n' || doc[i] == '\r')) ++i;
        if (i >= doc.size() || doc[i] != ':') { pos += needle.size(); continue; }
        ++i;
        while (i < doc.size() && (doc[i] == ' ' || doc[i] == '\t' || doc[i] == '\n' || doc[i] == '\r')) ++i;
        if (i >= doc.size() || doc[i] != '"') { pos += needle.size(); continue; }

        const size_t start = ++i;
        for (; i < doc.size(); ++i) {
            if (doc[i] == '\\') { ++i; continue; }
            if (doc[i] == '"') break;
        }
        if (i >= doc.size()) return false;

        out = unescape(doc.substr(start, i - start));
        return true;
    }
    return false;
}

} // namespace json
} // namespace dpresence
