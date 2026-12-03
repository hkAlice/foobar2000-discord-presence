#pragma once

#include <map>
#include <string>
#include <utility>
#include <vector>

namespace dpresence::json {

// Structured catalogue responses need object boundaries and Unicode strings.
// Bound the input, nesting and node count; malformed responses yield no result.
struct Value {
    enum class Type { null, string, number, boolean, object, array };
    Type type = Type::null;
    std::string scalar;
    std::map<std::string, Value> object;
    std::vector<Value> array;

    const Value& operator[](const std::string& key) const {
        static const Value empty;
        const auto found = object.find(key);
        return found == object.end() ? empty : found->second;
    }
    std::string text() const { return type == Type::string ? scalar : std::string(); }
    bool is_true() const { return type == Type::boolean && scalar == "true"; }
};

class Reader {
public:
    explicit Reader(const std::string& source) : m_source(source) {}
    bool read(Value& out) {
        if (m_source.size() > 512 * 1024) return false;
        Value value;
        if (!read_value(value, 0)) return false;
        whitespace();
        if (m_pos != m_source.size()) return false;
        out = std::move(value);
        return true;
    }

private:
    void whitespace() {
        while (m_pos < m_source.size() && (m_source[m_pos] == ' ' || m_source[m_pos] == '\t' ||
               m_source[m_pos] == '\r' || m_source[m_pos] == '\n')) ++m_pos;
    }
    bool consume(char c) {
        whitespace();
        if (m_pos == m_source.size() || m_source[m_pos] != c) return false;
        ++m_pos;
        return true;
    }
    bool hex4(unsigned& code) {
        code = 0;
        for (unsigned i = 0; i < 4; ++i) {
            if (m_pos == m_source.size()) return false;
            const char c = m_source[m_pos++];
            unsigned digit;
            if (c >= '0' && c <= '9') digit = c - '0';
            else if (c >= 'a' && c <= 'f') digit = c - 'a' + 10;
            else if (c >= 'A' && c <= 'F') digit = c - 'A' + 10;
            else return false;
            code = code * 16 + digit;
        }
        return true;
    }
    static void utf8(std::string& out, unsigned code) {
        if (code < 0x80) out += static_cast<char>(code);
        else if (code < 0x800) {
            out += static_cast<char>(0xc0 | (code >> 6));
            out += static_cast<char>(0x80 | (code & 0x3f));
        } else if (code < 0x10000) {
            out += static_cast<char>(0xe0 | (code >> 12));
            out += static_cast<char>(0x80 | ((code >> 6) & 0x3f));
            out += static_cast<char>(0x80 | (code & 0x3f));
        } else {
            out += static_cast<char>(0xf0 | (code >> 18));
            out += static_cast<char>(0x80 | ((code >> 12) & 0x3f));
            out += static_cast<char>(0x80 | ((code >> 6) & 0x3f));
            out += static_cast<char>(0x80 | (code & 0x3f));
        }
    }
    bool string(std::string& out) {
        if (!consume('"')) return false;
        while (m_pos < m_source.size()) {
            const unsigned char c = static_cast<unsigned char>(m_source[m_pos++]);
            if (c == '"') return true;
            if (c < 0x20) return false;
            if (c != '\\') { out += static_cast<char>(c); continue; }
            if (m_pos == m_source.size()) return false;
            switch (m_source[m_pos++]) {
            case '"': out += '"'; break;
            case '\\': out += '\\'; break;
            case '/': out += '/'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case 't': out += '\t'; break;
            case 'u': {
                unsigned code;
                if (!hex4(code)) return false;
                if (code >= 0xd800 && code <= 0xdbff) {
                    if (m_source.compare(m_pos, 2, "\\u") != 0) return false;
                    m_pos += 2;
                    unsigned low;
                    if (!hex4(low) || low < 0xdc00 || low > 0xdfff) return false;
                    code = 0x10000 + ((code - 0xd800) << 10) + low - 0xdc00;
                } else if (code >= 0xdc00 && code <= 0xdfff) return false;
                utf8(out, code);
                break;
            }
            default: return false;
            }
        }
        return false;
    }
    bool digits() {
        const size_t start = m_pos;
        while (m_pos < m_source.size() && m_source[m_pos] >= '0' && m_source[m_pos] <= '9') ++m_pos;
        return m_pos != start;
    }
    bool read_value(Value& out, unsigned depth) {
        if (depth > 32 || ++m_nodes > 20000) return false;
        whitespace();
        if (m_pos == m_source.size()) return false;
        const char c = m_source[m_pos];
        if (c == '"') { out.type = Value::Type::string; return string(out.scalar); }
        if (c == '{') {
            out.type = Value::Type::object;
            ++m_pos;
            if (consume('}')) return true;
            do {
                std::string key;
                Value value;
                if (!string(key) || !consume(':') || !read_value(value, depth + 1)) return false;
                if (!out.object.emplace(std::move(key), std::move(value)).second) return false;
                if (consume('}')) return true;
            } while (consume(','));
            return false;
        }
        if (c == '[') {
            out.type = Value::Type::array;
            ++m_pos;
            if (consume(']')) return true;
            do {
                Value value;
                if (!read_value(value, depth + 1)) return false;
                out.array.push_back(std::move(value));
                if (consume(']')) return true;
            } while (consume(','));
            return false;
        }
        for (const char* literal : {"true", "false", "null"}) {
            const std::string word(literal);
            if (m_source.compare(m_pos, word.size(), word) == 0) {
                m_pos += word.size();
                if (word != "null") { out.type = Value::Type::boolean; out.scalar = word; }
                return true;
            }
        }
        const size_t start = m_pos;
        if (m_source[m_pos] == '-') ++m_pos;
        if (m_pos == m_source.size()) return false;
        if (m_source[m_pos] == '0') ++m_pos;
        else if (!digits()) return false;
        if (m_pos < m_source.size() && m_source[m_pos] == '.') { ++m_pos; if (!digits()) return false; }
        if (m_pos < m_source.size() && (m_source[m_pos] == 'e' || m_source[m_pos] == 'E')) {
            ++m_pos;
            if (m_pos < m_source.size() && (m_source[m_pos] == '+' || m_source[m_pos] == '-')) ++m_pos;
            if (!digits()) return false;
        }
        out.type = Value::Type::number;
        out.scalar = m_source.substr(start, m_pos - start);
        return true;
    }
    const std::string& m_source;
    size_t m_pos = 0, m_nodes = 0;
};

inline bool parse(const std::string& source, Value& out) { return Reader(source).read(out); }

} // namespace dpresence::json
