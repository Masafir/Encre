#include "core/json.h"

#include <windows.h>

#include <cstdio>
#include <cstdlib>

#include "core/pdf.h"

namespace encre::json {
namespace {

void DumpStr(const std::string& s, std::string& out) {
    out += '"';
    for (unsigned char c : s) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20) {
                char buf[8];
                std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                out += buf;
            } else {
                out += char(c);
            }
        }
    }
    out += '"';
}

void DumpTo(const Value& v, std::string& out) {
    switch (v.t) {
    case Value::T::Null: out += "null"; break;
    case Value::T::Bool: out += v.b ? "true" : "false"; break;
    case Value::T::Num: out += pdf::Num(v.n); break;
    case Value::T::Str: DumpStr(v.s, out); break;
    case Value::T::Arr:
        out += '[';
        for (size_t i = 0; i < v.arr.size(); ++i) {
            if (i)
                out += ',';
            DumpTo(v.arr[i], out);
        }
        out += ']';
        break;
    case Value::T::Obj:
        out += '{';
        for (size_t i = 0; i < v.obj.size(); ++i) {
            if (i)
                out += ',';
            DumpStr(v.obj[i].first, out);
            out += ':';
            DumpTo(v.obj[i].second, out);
        }
        out += '}';
        break;
    }
}

struct Reader {
    std::string_view s;
    size_t p = 0;
    void Ws() {
        while (p < s.size() && (s[p] == ' ' || s[p] == '\n' || s[p] == '\r' || s[p] == '\t'))
            ++p;
    }
    void PutUtf8(unsigned cp, std::string& out) {
        if (cp < 0x80) {
            out += char(cp);
        } else if (cp < 0x800) {
            out += char(0xC0 | (cp >> 6));
            out += char(0x80 | (cp & 0x3F));
        } else if (cp < 0x10000) {
            out += char(0xE0 | (cp >> 12));
            out += char(0x80 | ((cp >> 6) & 0x3F));
            out += char(0x80 | (cp & 0x3F));
        } else {
            out += char(0xF0 | (cp >> 18));
            out += char(0x80 | ((cp >> 12) & 0x3F));
            out += char(0x80 | ((cp >> 6) & 0x3F));
            out += char(0x80 | (cp & 0x3F));
        }
    }
    bool Str(std::string& out) {
        if (p >= s.size() || s[p] != '"')
            return false;
        ++p;
        while (p < s.size() && s[p] != '"') {
            char c = s[p++];
            if (c != '\\') {
                out += c;
                continue;
            }
            if (p >= s.size())
                return false;
            char e = s[p++];
            switch (e) {
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case 't': out += '\t'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'u': {
                if (p + 4 > s.size())
                    return false;
                unsigned cp = unsigned(std::strtoul(std::string(s.substr(p, 4)).c_str(), nullptr, 16));
                p += 4;
                if (cp >= 0xD800 && cp < 0xDC00 && p + 6 <= s.size() && s[p] == '\\' && s[p + 1] == 'u') {
                    unsigned lo = unsigned(std::strtoul(std::string(s.substr(p + 2, 4)).c_str(), nullptr, 16));
                    p += 6;
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                }
                PutUtf8(cp, out);
                break;
            }
            default: out += e;
            }
        }
        if (p >= s.size())
            return false;
        ++p;
        return true;
    }
    bool Val(Value& v, int depth) {
        Ws();
        if (p >= s.size() || depth > 64)
            return false;
        char c = s[p];
        if (c == '{') {
            ++p;
            v = Value::Obj();
            Ws();
            if (p < s.size() && s[p] == '}') {
                ++p;
                return true;
            }
            for (;;) {
                Ws();
                std::string key;
                if (!Str(key))
                    return false;
                Ws();
                if (p >= s.size() || s[p] != ':')
                    return false;
                ++p;
                Value item;
                if (!Val(item, depth + 1))
                    return false;
                v.obj.emplace_back(std::move(key), std::move(item));
                Ws();
                if (p < s.size() && s[p] == ',') {
                    ++p;
                    continue;
                }
                if (p < s.size() && s[p] == '}') {
                    ++p;
                    return true;
                }
                return false;
            }
        }
        if (c == '[') {
            ++p;
            v = Value::Arr();
            Ws();
            if (p < s.size() && s[p] == ']') {
                ++p;
                return true;
            }
            for (;;) {
                Value item;
                if (!Val(item, depth + 1))
                    return false;
                v.arr.push_back(std::move(item));
                Ws();
                if (p < s.size() && s[p] == ',') {
                    ++p;
                    continue;
                }
                if (p < s.size() && s[p] == ']') {
                    ++p;
                    return true;
                }
                return false;
            }
        }
        if (c == '"') {
            v = Value::Str("");
            return Str(v.s);
        }
        if (s.substr(p, 4) == "true") {
            p += 4;
            v = Value::Bool(true);
            return true;
        }
        if (s.substr(p, 5) == "false") {
            p += 5;
            v = Value::Bool(false);
            return true;
        }
        if (s.substr(p, 4) == "null") {
            p += 4;
            v = Value();
            return true;
        }
        size_t start = p;
        while (p < s.size() && (isdigit(static_cast<unsigned char>(s[p])) || s[p] == '-' || s[p] == '+' || s[p] == '.' ||
                                s[p] == 'e' || s[p] == 'E'))
            ++p;
        if (p == start)
            return false;
        v = Value::Num(std::strtod(std::string(s.substr(start, p - start)).c_str(), nullptr));
        return true;
    }
};

} // namespace

std::string Dump(const Value& v) {
    std::string out;
    DumpTo(v, out);
    return out;
}

bool Parse(std::string_view text, Value& out) {
    Reader r{text};
    return r.Val(out, 0);
}

std::string Utf8(std::wstring_view w) {
    if (w.empty())
        return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(size_t(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

std::wstring Wide(std::string_view s) {
    if (s.empty())
        return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(size_t(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
    return w;
}

std::string Base64(std::string_view bytes) {
    static const char* t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((bytes.size() + 2) / 3 * 4);
    size_t i = 0;
    for (; i + 2 < bytes.size(); i += 3) {
        unsigned v = (uint8_t(bytes[i]) << 16) | (uint8_t(bytes[i + 1]) << 8) | uint8_t(bytes[i + 2]);
        out += t[v >> 18];
        out += t[(v >> 12) & 63];
        out += t[(v >> 6) & 63];
        out += t[v & 63];
    }
    if (i < bytes.size()) {
        unsigned v = uint8_t(bytes[i]) << 16;
        if (i + 1 < bytes.size())
            v |= uint8_t(bytes[i + 1]) << 8;
        out += t[v >> 18];
        out += t[(v >> 12) & 63];
        out += i + 1 < bytes.size() ? t[(v >> 6) & 63] : '=';
        out += '=';
    }
    return out;
}

std::string Unbase64(std::string_view text) {
    auto val = [](char c) -> int {
        if (c >= 'A' && c <= 'Z')
            return c - 'A';
        if (c >= 'a' && c <= 'z')
            return c - 'a' + 26;
        if (c >= '0' && c <= '9')
            return c - '0' + 52;
        if (c == '+')
            return 62;
        if (c == '/')
            return 63;
        return -1;
    };
    std::string out;
    unsigned buf = 0;
    int bits = 0;
    for (char c : text) {
        int v = val(c);
        if (v < 0)
            continue;
        buf = (buf << 6) | unsigned(v);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out += char((buf >> bits) & 0xff);
        }
    }
    return out;
}

} // namespace encre::json
