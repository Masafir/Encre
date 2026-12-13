#include "core/pdf.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "core/flate.h"

namespace encre::pdf {

// ---------------------------------------------------------------------------------------------
// Objets

const Obj* Obj::Get(std::string_view key) const {
    for (const auto& kv : d)
        if (kv.k == key)
            return &kv.v;
    return nullptr;
}
Obj* Obj::Get(std::string_view key) {
    for (auto& kv : d)
        if (kv.k == key)
            return &kv.v;
    return nullptr;
}
void Obj::Set(std::string_view key, Obj v) {
    if (auto* o = Get(key)) {
        *o = std::move(v);
        return;
    }
    d.push_back({std::string(key), std::move(v)});
}
void Obj::Erase(std::string_view key) {
    d.erase(std::remove_if(d.begin(), d.end(), [&](const KV& kv) { return kv.k == key; }), d.end());
}
Obj Obj::Int(long long v) {
    Obj o;
    o.t = T::Int;
    o.i = v;
    return o;
}
Obj Obj::Real(double v) {
    Obj o;
    o.t = T::Real;
    o.r = v;
    return o;
}
Obj Obj::Name(std::string_view n) {
    Obj o;
    o.t = T::Name;
    o.s = n;
    return o;
}
Obj Obj::Str(std::string_view bytes) {
    Obj o;
    o.t = T::Str;
    o.s = bytes;
    return o;
}
Obj Obj::Ref(int num, int gen) {
    Obj o;
    o.t = T::Ref;
    o.num = num;
    o.gen = gen;
    return o;
}
Obj Obj::Array(std::vector<Obj> items) {
    Obj o;
    o.t = T::Array;
    o.a = std::move(items);
    return o;
}
Obj Obj::Dict() {
    Obj o;
    o.t = T::Dict;
    return o;
}
Obj Obj::Bool(bool v) {
    Obj o;
    o.t = T::Bool;
    o.b = v;
    return o;
}

bool IsWhite(char c) {
    return c == ' ' || c == '\n' || c == '\r' || c == '\t' || c == '\f' || c == '\0';
}
bool IsDelim(char c) {
    return c == '(' || c == ')' || c == '<' || c == '>' || c == '[' || c == ']' || c == '{' || c == '}' || c == '/' ||
           c == '%';
}

std::string Num(double v) {
    if (!std::isfinite(v))
        return "0";
    double rounded = std::round(v);
    if (std::fabs(v - rounded) < 1e-6 && std::fabs(rounded) < 1e15) {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%lld", static_cast<long long>(rounded));
        return buf;
    }
    char buf[48];
    std::snprintf(buf, sizeof(buf), "%.4f", v);
    std::string s = buf;
    while (!s.empty() && s.back() == '0')
        s.pop_back();
    if (!s.empty() && s.back() == '.')
        s.pop_back();
    if (s == "-0")
        s = "0";
    return s;
}

namespace {
void WriteName(std::string_view n, std::string& out) {
    out += '/';
    static const char* hex = "0123456789ABCDEF";
    for (unsigned char c : n) {
        if (c < 33 || c > 126 || c == '#' || IsDelim(char(c))) {
            out += '#';
            out += hex[c >> 4];
            out += hex[c & 15];
        } else {
            out += char(c);
        }
    }
}
} // namespace

void Write(const Obj& o, std::string& out) {
    switch (o.t) {
    case T::Null:
        out += "null";
        break;
    case T::Bool:
        out += o.b ? "true" : "false";
        break;
    case T::Int:
        out += std::to_string(o.i);
        break;
    case T::Real:
        out += Num(o.r);
        break;
    case T::Str: {
        static const char* hex = "0123456789ABCDEF";
        out += '<';
        for (unsigned char c : o.s) {
            out += hex[c >> 4];
            out += hex[c & 15];
        }
        out += '>';
        break;
    }
    case T::Name:
        WriteName(o.s, out);
        break;
    case T::Array:
        out += '[';
        for (size_t k = 0; k < o.a.size(); ++k) {
            if (k)
                out += ' ';
            Write(o.a[k], out);
        }
        out += ']';
        break;
    case T::Dict:
    case T::Stream: {
        out += "<<";
        for (const auto& kv : o.d) {
            if (o.t == T::Stream && kv.k == "Length")
                continue;
            WriteName(kv.k, out);
            out += ' ';
            Write(kv.v, out);
        }
        if (o.t == T::Stream)
            out += "/Length " + std::to_string(o.data.size());
        out += ">>";
        if (o.t == T::Stream) {
            out += "\nstream\n";
            out += o.data;
            out += "\nendstream";
        }
        break;
    }
    case T::Ref:
        out += std::to_string(o.num) + " " + std::to_string(o.gen) + " R";
        break;
    }
}

// ---------------------------------------------------------------------------------------------
// Analyse

void Parser::SkipSpace() {
    while (pos_ < b_.size()) {
        char c = b_[pos_];
        if (IsWhite(c)) {
            ++pos_;
        } else if (c == '%') {
            while (pos_ < b_.size() && b_[pos_] != '\n' && b_[pos_] != '\r')
                ++pos_;
        } else {
            break;
        }
    }
}

bool Parser::Keyword(std::string_view kw) {
    SkipSpace();
    if (b_.substr(pos_, kw.size()) != kw)
        return false;
    size_t end = pos_ + kw.size();
    if (end < b_.size() && !IsWhite(b_[end]) && !IsDelim(b_[end]))
        return false;
    pos_ = end;
    return true;
}

bool Parser::ReadInt(long long& v) {
    SkipSpace();
    size_t p = pos_;
    bool neg = false;
    if (p < b_.size() && (b_[p] == '-' || b_[p] == '+')) {
        neg = b_[p] == '-';
        ++p;
    }
    size_t start = p;
    long long value = 0;
    while (p < b_.size() && b_[p] >= '0' && b_[p] <= '9') {
        value = value * 10 + (b_[p] - '0');
        if (value > (1LL << 50))
            return false;
        ++p;
    }
    if (p == start)
        return false;
    if (p < b_.size() && b_[p] == '.')
        return false;
    pos_ = p;
    v = neg ? -value : value;
    return true;
}

bool Parser::ParseNumberOrRef(Obj& out) {
    size_t p = pos_;
    bool neg = false, real = false, digits = false;
    while (p < b_.size() && (b_[p] == '-' || b_[p] == '+')) {
        neg = neg != (b_[p] == '-');
        ++p;
    }
    long long ip = 0;
    double frac = 0, scale = 1;
    while (p < b_.size()) {
        char c = b_[p];
        if (c >= '0' && c <= '9') {
            digits = true;
            if (real) {
                scale /= 10;
                frac += (c - '0') * scale;
            } else if (ip < (1LL << 52)) {
                ip = ip * 10 + (c - '0');
            }
            ++p;
        } else if (c == '.' && !real) {
            real = true;
            ++p;
        } else {
            break;
        }
    }
    if (!digits && !real)
        return false;
    pos_ = p;
    if (real) {
        out = Obj::Real((neg ? -1 : 1) * (double(ip) + frac));
        return true;
    }
    out = Obj::Int(neg ? -ip : ip);
    // « n g R » : référence indirecte
    if (!neg && ip <= 0x7fffffff) {
        size_t save = pos_;
        long long gen;
        if (ReadInt(gen) && gen >= 0 && gen < 65536) {
            SkipSpace();
            if (pos_ < b_.size() && b_[pos_] == 'R' &&
                (pos_ + 1 >= b_.size() || IsWhite(b_[pos_ + 1]) || IsDelim(b_[pos_ + 1]))) {
                ++pos_;
                out = Obj::Ref(int(ip), int(gen));
                return true;
            }
        }
        pos_ = save;
    }
    return true;
}

bool Parser::ParseString(Obj& out) {
    ++pos_; // (
    std::string s;
    int depth = 1;
    while (pos_ < b_.size()) {
        char c = b_[pos_++];
        if (c == '\\') {
            if (pos_ >= b_.size())
                break;
            char e = b_[pos_++];
            switch (e) {
            case 'n': s += '\n'; break;
            case 'r': s += '\r'; break;
            case 't': s += '\t'; break;
            case 'b': s += '\b'; break;
            case 'f': s += '\f'; break;
            case '\r':
                if (pos_ < b_.size() && b_[pos_] == '\n')
                    ++pos_;
                break;
            case '\n': break;
            default:
                if (e >= '0' && e <= '7') {
                    int v = e - '0';
                    for (int k = 0; k < 2 && pos_ < b_.size() && b_[pos_] >= '0' && b_[pos_] <= '7'; ++k)
                        v = v * 8 + (b_[pos_++] - '0');
                    s += char(v & 0xff);
                } else {
                    s += e;
                }
            }
        } else if (c == '(') {
            ++depth;
            s += c;
        } else if (c == ')') {
            if (--depth == 0)
                break;
            s += c;
        } else {
            s += c;
        }
    }
    out = Obj::Str(s);
    return true;
}

bool Parser::ParseHex(Obj& out) {
    ++pos_; // <
    std::string s;
    int hi = -1;
    while (pos_ < b_.size() && b_[pos_] != '>') {
        char c = b_[pos_++];
        int v = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (v < 0)
            continue;
        if (hi < 0) {
            hi = v;
        } else {
            s += char(hi * 16 + v);
            hi = -1;
        }
    }
    if (hi >= 0)
        s += char(hi * 16);
    if (pos_ < b_.size())
        ++pos_;
    out = Obj::Str(s);
    return true;
}

bool Parser::ParseName(Obj& out) {
    ++pos_; // /
    std::string s;
    while (pos_ < b_.size() && !IsWhite(b_[pos_]) && !IsDelim(b_[pos_])) {
        char c = b_[pos_++];
        if (c == '#' && pos_ + 1 < b_.size() && isxdigit(static_cast<unsigned char>(b_[pos_])) &&
            isxdigit(static_cast<unsigned char>(b_[pos_ + 1]))) {
            char hex[3] = {b_[pos_], b_[pos_ + 1], 0};
            s += char(std::strtol(hex, nullptr, 16));
            pos_ += 2;
        } else {
            s += c;
        }
    }
    out = Obj::Name(s);
    return true;
}

bool Parser::Parse(Obj& out, int depth) {
    SkipSpace();
    if (pos_ >= b_.size() || depth > 64)
        return false;
    char c = b_[pos_];
    if (c == '/')
        return ParseName(out);
    if (c == '(')
        return ParseString(out);
    if (c == '<') {
        if (pos_ + 1 < b_.size() && b_[pos_ + 1] == '<') {
            pos_ += 2;
            out = Obj::Dict();
            for (;;) {
                SkipSpace();
                if (pos_ >= b_.size())
                    return true;
                if (b_[pos_] == '>') {
                    pos_ += (pos_ + 1 < b_.size() && b_[pos_ + 1] == '>') ? 2 : 1;
                    return true;
                }
                Obj key;
                if (b_[pos_] != '/') { // clé invalide : on saute le jeton
                    size_t before = pos_;
                    if (!Parse(key, depth + 1) && pos_ == before)
                        ++pos_;
                    continue;
                }
                ParseName(key);
                Obj value;
                size_t before = pos_;
                if (!Parse(value, depth + 1)) {
                    if (pos_ == before) {
                        SkipSpace();
                        if (pos_ < b_.size() && b_[pos_] == '>')
                            continue;
                        if (Keyword("endobj") || Keyword("stream")) {
                            pos_ = before;
                            return true;
                        }
                        ++pos_;
                    }
                    continue;
                }
                if (value.t != T::Null)
                    out.d.push_back({key.s, std::move(value)});
            }
        }
        return ParseHex(out);
    }
    if (c == '[') {
        ++pos_;
        out = Obj::Array();
        for (;;) {
            SkipSpace();
            if (pos_ >= b_.size())
                return true;
            if (b_[pos_] == ']') {
                ++pos_;
                return true;
            }
            Obj item;
            size_t before = pos_;
            if (!Parse(item, depth + 1)) {
                if (Keyword("endobj")) {
                    pos_ = before;
                    return true;
                }
                if (pos_ == before)
                    ++pos_;
                continue;
            }
            out.a.push_back(std::move(item));
        }
    }
    if (c == '-' || c == '+' || c == '.' || (c >= '0' && c <= '9'))
        return ParseNumberOrRef(out);
    if (Keyword("true")) {
        out = Obj::Bool(true);
        return true;
    }
    if (Keyword("false")) {
        out = Obj::Bool(false);
        return true;
    }
    if (Keyword("null")) {
        out = Obj();
        return true;
    }
    return false;
}

// ---------------------------------------------------------------------------------------------
// Fichier

namespace {

size_t FindLast(std::string_view hay, std::string_view needle, size_t from = std::string_view::npos) {
    return hay.rfind(needle, from);
}

bool Unpredict(std::string& data, const Obj* parms) {
    if (!parms || !parms->IsDict())
        return true;
    const Obj* pred = parms->Get("Predictor");
    int predictor = pred ? int(pred->Num()) : 1;
    if (predictor < 10)
        return predictor == 1;
    auto get = [&](const char* k, int def) {
        const Obj* o = parms->Get(k);
        return o && o->IsNum() ? int(o->Num()) : def;
    };
    int colors = get("Colors", 1), bpc = get("BitsPerComponent", 8), columns = get("Columns", 1);
    int bpp = std::max(1, colors * bpc / 8);
    size_t row = size_t((columns * colors * bpc + 7) / 8);
    if (row == 0)
        return false;
    std::string out;
    out.reserve(data.size());
    std::vector<uint8_t> prev(row, 0), cur(row);
    size_t p = 0;
    while (p + 1 <= data.size()) {
        int type = uint8_t(data[p++]);
        size_t take = std::min(row, data.size() - p);
        std::fill(cur.begin(), cur.end(), 0);
        std::memcpy(cur.data(), data.data() + p, take);
        p += take;
        for (size_t k = 0; k < row; ++k) {
            uint8_t left = k >= size_t(bpp) ? cur[k - bpp] : 0;
            uint8_t up = prev[k];
            uint8_t ul = k >= size_t(bpp) ? prev[k - bpp] : 0;
            switch (type) {
            case 1: cur[k] = uint8_t(cur[k] + left); break;
            case 2: cur[k] = uint8_t(cur[k] + up); break;
            case 3: cur[k] = uint8_t(cur[k] + ((left + up) >> 1)); break;
            case 4: {
                int pa = std::abs(up - ul), pb = std::abs(left - ul), pc = std::abs(left + up - 2 * ul);
                uint8_t pr = (pa <= pb && pa <= pc) ? left : (pb <= pc ? up : ul);
                cur[k] = uint8_t(cur[k] + pr);
                break;
            }
            default: break;
            }
        }
        out.append(reinterpret_cast<const char*>(cur.data()), take);
        prev = cur;
    }
    data.swap(out);
    return true;
}

} // namespace

bool File::Decode(const Obj& stream, std::string& out) {
    out = stream.data;
    const Obj* f = stream.Get("Filter");
    if (!f)
        return true;
    Obj filter = Resolve(*f);
    std::vector<Obj> filters = filter.t == T::Array ? filter.a : std::vector<Obj>{filter};
    Obj parmsObj;
    if (const Obj* p = stream.Get("DecodeParms"))
        parmsObj = Resolve(*p);
    for (size_t k = 0; k < filters.size(); ++k) {
        const Obj* parms = parmsObj.t == T::Array ? (k < parmsObj.a.size() ? &parmsObj.a[k] : nullptr) : &parmsObj;
        Obj resolvedParms;
        if (parms && parms->t == T::Ref) {
            resolvedParms = Resolve(*parms);
            parms = &resolvedParms;
        }
        if (filters[k].IsName("FlateDecode") || filters[k].IsName("Fl")) {
            std::string dec;
            flate::Inflate(out, dec); // un flux tronqué donne souvent assez de données
            out.swap(dec);
            if (!Unpredict(out, parms))
                return false;
        } else {
            return false;
        }
    }
    return true;
}

bool File::ParseIndirectAt(long long off, int expectNum, Obj& out) {
    if (off < 0 || size_t(off) >= bytes_.size())
        return false;
    Parser p(bytes_, size_t(off));
    long long num, gen;
    if (!p.ReadInt(num) || !p.ReadInt(gen) || !p.Keyword("obj"))
        return false;
    if (expectNum >= 0 && num != expectNum)
        return false;
    if (!p.Parse(out))
        out = Obj();
    if (out.t == T::Dict && p.Keyword("stream")) {
        size_t s = p.Pos();
        if (s < bytes_.size() && bytes_[s] == '\r')
            ++s;
        if (s < bytes_.size() && bytes_[s] == '\n')
            ++s;
        long long len = -1;
        if (const Obj* l = out.Get("Length")) {
            if (l->t == T::Ref) {
                if (resolving_ < 8) {
                    ++resolving_;
                    Obj r = Resolve(*l);
                    --resolving_;
                    if (r.IsNum())
                        len = (long long)r.Num();
                }
            } else if (l->IsNum()) {
                len = (long long)l->Num();
            }
        }
        bool ok = false;
        if (len >= 0 && s + size_t(len) <= bytes_.size()) {
            Parser q(bytes_, s + size_t(len));
            ok = q.Keyword("endstream");
        }
        if (!ok) {
            size_t e = bytes_.find("endstream", s);
            if (e == std::string::npos)
                e = bytes_.size();
            size_t end = e;
            if (end > s && bytes_[end - 1] == '\n')
                --end;
            if (end > s && bytes_[end - 1] == '\r')
                --end;
            len = (long long)(end - s);
        }
        out.t = T::Stream;
        out.data.assign(bytes_, s, size_t(len));
    }
    return true;
}

bool File::ReadXrefAt(long long off, std::vector<long long>& seen) {
    if (off <= 0 || size_t(off) >= bytes_.size() || std::find(seen.begin(), seen.end(), off) != seen.end() ||
        seen.size() > 512)
        return false;
    seen.push_back(off);
    Parser p(bytes_, size_t(off));
    Obj section;
    if (p.Keyword("xref")) {
        for (;;) {
            p.SkipSpace();
            if (p.Keyword("trailer"))
                break;
            long long start, count;
            if (!p.ReadInt(start) || !p.ReadInt(count) || count < 0)
                return false;
            for (long long k = 0; k < count; ++k) {
                long long o, g;
                if (!p.ReadInt(o) || !p.ReadInt(g))
                    return false;
                bool used = p.Keyword("n");
                if (!used && !p.Keyword("f"))
                    return false;
                int num = int(start + k);
                if (!xref_.count(num)) {
                    Entry e;
                    e.type = used ? 1 : 0;
                    e.off = o;
                    e.gen = int(g);
                    if (!(used && o == 0))
                        xref_[num] = e;
                }
            }
        }
        if (!p.Parse(section) || section.t != T::Dict)
            return false;
        if (const Obj* stm = section.Get("XRefStm"); stm && stm->IsNum())
            ReadXrefAt((long long)stm->Num(), seen);
    } else {
        if (!ParseIndirectAt(off, -1, section) || section.t != T::Stream)
            return false;
        std::string data;
        if (!Decode(section, data))
            return false;
        const Obj* w = section.Get("W");
        if (!w || w->t != T::Array || w->a.size() < 3)
            return false;
        int w0 = int(w->a[0].Num()), w1 = int(w->a[1].Num()), w2 = int(w->a[2].Num());
        int rowLen = w0 + w1 + w2;
        if (rowLen <= 0 || w0 > 8 || w1 > 8 || w2 > 8)
            return false;
        std::vector<long long> index;
        if (const Obj* ix = section.Get("Index"); ix && ix->t == T::Array) {
            for (const auto& v : ix->a)
                index.push_back((long long)v.Num());
        } else {
            const Obj* sz = section.Get("Size");
            index = {0, sz ? (long long)sz->Num() : 0};
        }
        size_t p0 = 0;
        auto field = [&](int width, long long def) {
            if (width == 0)
                return def;
            long long v = 0;
            for (int k = 0; k < width; ++k)
                v = (v << 8) | uint8_t(data[p0++]);
            return v;
        };
        for (size_t k = 0; k + 1 < index.size(); k += 2) {
            for (long long j = 0; j < index[k + 1]; ++j) {
                if (p0 + size_t(rowLen) > data.size())
                    break;
                long long type = field(w0, 1), a = field(w1, 0), b = field(w2, 0);
                int num = int(index[k] + j);
                if (xref_.count(num))
                    continue;
                Entry e;
                e.type = uint8_t(type);
                e.off = a;
                e.gen = int(b);
                if (type == 1 || type == 2)
                    xref_[num] = e;
                else if (type == 0)
                    xref_[num] = e;
            }
        }
    }
    if (trailer.t == T::Null) {
        trailer = section;
        trailer.t = T::Dict;
        trailer.data.clear();
    } else {
        // Les sections plus anciennes complètent les clés manquantes (cas rare : /Root seulement ailleurs).
        for (const char* key : {"Root", "Info", "ID", "Encrypt"})
            if (!trailer.Get(key))
                if (const Obj* v = section.Get(key))
                    trailer.Set(key, *v);
    }
    if (const Obj* prev = section.Get("Prev"); prev && prev->IsNum())
        ReadXrefAt((long long)prev->Num(), seen);
    return true;
}

bool File::ReadXrefChain(long long start) {
    std::vector<long long> seen;
    return ReadXrefAt(start, seen);
}

bool File::Rebuild() {
    repaired = true;
    xref_.clear();
    cache_.clear();
    objStmIndex_.clear();
    objStmData_.clear();
    trailer = Obj();
    std::string_view b = bytes_;
    // Repère « n g obj » en début de ligne (ou après un délimiteur).
    for (size_t pos = b.find("obj"); pos != std::string_view::npos; pos = b.find("obj", pos + 3)) {
        size_t after = pos + 3;
        if (after < b.size() && !IsWhite(b[after]) && !IsDelim(b[after]))
            continue;
        size_t q = pos;
        while (q > 0 && IsWhite(b[q - 1]))
            --q;
        size_t g1 = q;
        while (q > 0 && isdigit(static_cast<unsigned char>(b[q - 1])))
            --q;
        if (q == g1)
            continue;
        size_t g0 = q;
        while (q > 0 && IsWhite(b[q - 1]))
            --q;
        if (q == g0)
            continue;
        size_t n1 = q;
        while (q > 0 && isdigit(static_cast<unsigned char>(b[q - 1])))
            --q;
        if (q == n1 || (q > 0 && !IsWhite(b[q - 1]) && !IsDelim(b[q - 1])))
            continue;
        int num = std::atoi(std::string(b.substr(q, n1 - q)).c_str());
        int gen = std::atoi(std::string(b.substr(g0, g1 - g0)).c_str());
        Entry e;
        e.type = 1;
        e.off = (long long)q;
        e.gen = gen;
        xref_[num] = e; // la dernière occurrence l'emporte
    }
    // Objets contenus dans des flux d'objets, et dictionnaire de fin.
    Obj bestTrailer;
    std::vector<std::pair<int, Entry>> direct(xref_.begin(), xref_.end());
    for (const auto& [num, e] : direct) {
        Obj o;
        if (!ParseIndirectAt(e.off, num, o) || o.t != T::Stream)
            continue;
        const Obj* type = o.Get("Type");
        if (type && type->IsName("ObjStm")) {
            std::string data;
            const Obj* n = o.Get("N");
            const Obj* first = o.Get("First");
            if (!n || !first || !Decode(o, data))
                continue;
            Parser p(data);
            for (int k = 0; k < int(n->Num()); ++k) {
                long long on, oo;
                if (!p.ReadInt(on) || !p.ReadInt(oo))
                    break;
                if (!xref_.count(int(on)) || xref_[int(on)].type == 2) {
                    Entry ce;
                    ce.type = 2;
                    ce.off = num;
                    ce.gen = k;
                    xref_[int(on)] = ce;
                }
            }
        } else if (type && type->IsName("XRef") && o.Get("Root")) {
            bestTrailer = o;
        }
    }
    for (size_t pos = b.rfind("trailer"); pos != std::string_view::npos;
         pos = pos ? b.rfind("trailer", pos - 1) : std::string_view::npos) {
        Parser p(bytes_, pos + 7);
        Obj t;
        if (p.Parse(t) && t.t == T::Dict && t.Get("Root")) {
            bestTrailer = t;
            break;
        }
        if (pos == 0)
            break;
    }
    if (bestTrailer.t == T::Null) {
        for (const auto& [num, e] : xref_) {
            Obj o = Object(num);
            if (o.IsDict() && o.Get("Type") && o.Get("Type")->IsName("Catalog")) {
                bestTrailer = Obj::Dict();
                bestTrailer.Set("Root", Obj::Ref(num, e.gen));
                break;
            }
        }
    }
    if (bestTrailer.t == T::Null)
        return false;
    trailer = bestTrailer;
    trailer.t = T::Dict;
    trailer.data.clear();
    cache_.clear();
    return true;
}

Obj File::Object(int num) {
    if (auto it = cache_.find(num); it != cache_.end())
        return it->second;
    auto it = xref_.find(num);
    if (it == xref_.end() || resolving_ > 32)
        return Obj();
    const Entry e = it->second;
    Obj out;
    ++resolving_;
    if (e.type == 1) {
        if (!ParseIndirectAt(e.off, num, out))
            out = Obj();
    } else if (e.type == 2) {
        int stm = int(e.off);
        if (!objStmData_.count(stm)) {
            Obj s = Object(stm);
            std::string data;
            std::vector<std::pair<int, long long>> idx;
            if (s.t == T::Stream && Decode(s, data)) {
                const Obj* n = s.Get("N");
                const Obj* first = s.Get("First");
                long long f = first ? (long long)first->Num() : 0;
                Parser p(data);
                for (int k = 0; n && k < int(n->Num()); ++k) {
                    long long on, oo;
                    if (!p.ReadInt(on) || !p.ReadInt(oo))
                        break;
                    idx.push_back({int(on), f + oo});
                }
            }
            objStmData_[stm] = std::move(data);
            objStmIndex_[stm] = std::move(idx);
        }
        const auto& idx = objStmIndex_[stm];
        const auto& data = objStmData_[stm];
        long long at = -1;
        if (e.gen >= 0 && size_t(e.gen) < idx.size() && idx[size_t(e.gen)].first == num)
            at = idx[size_t(e.gen)].second;
        else
            for (const auto& [on, oo] : idx)
                if (on == num)
                    at = oo;
        if (at >= 0 && size_t(at) < data.size()) {
            Parser p(data, size_t(at));
            if (!p.Parse(out))
                out = Obj();
        }
    }
    --resolving_;
    cache_[num] = out;
    return out;
}

Obj File::Resolve(const Obj& o, int depth) {
    if (o.t != T::Ref)
        return o;
    if (depth > 32)
        return Obj();
    return Resolve(Object(o.num), depth + 1);
}

namespace {
std::vector<double> Rect4(const Obj& o) {
    if (o.t != T::Array || o.a.size() < 4)
        return {};
    std::vector<double> r;
    for (int k = 0; k < 4; ++k)
        r.push_back(o.a[size_t(k)].Num());
    return r;
}
} // namespace

void File::WalkPages(const Obj& node, Obj inheritedRes, bool hasRes, std::vector<double> media, std::vector<double> crop,
                     int rotate, int depth, std::vector<int>& seen) {
    if (depth > 64 || node.t != T::Ref)
        return;
    if (std::find(seen.begin(), seen.end(), node.num) != seen.end())
        return;
    seen.push_back(node.num);
    Obj dict = Resolve(node);
    if (!dict.IsDict())
        return;
    if (const Obj* r = dict.Get("Resources")) {
        inheritedRes = *r;
        hasRes = true;
    }
    if (const Obj* m = dict.Get("MediaBox")) {
        auto v = Rect4(Resolve(*m));
        if (!v.empty())
            media = v;
    }
    if (const Obj* c = dict.Get("CropBox")) {
        auto v = Rect4(Resolve(*c));
        if (!v.empty())
            crop = v;
    }
    if (const Obj* rot = dict.Get("Rotate")) {
        Obj rv = Resolve(*rot);
        if (rv.IsNum())
            rotate = int(rv.Num());
    }
    const Obj* type = dict.Get("Type");
    const Obj* kids = dict.Get("Kids");
    bool isTree = (type && type->IsName("Pages")) || (kids && !(type && type->IsName("Page")));
    if (isTree) {
        if (!kids)
            return;
        Obj k = Resolve(*kids);
        if (k.t != T::Array)
            return;
        for (const auto& kid : k.a)
            WalkPages(kid, inheritedRes, hasRes, media, crop, rotate, depth + 1, seen);
        return;
    }
    Page pg;
    pg.num = node.num;
    pg.gen = node.gen;
    if (media.empty())
        media = {0, 0, 612, 792};
    auto norm = [](std::vector<double> r) {
        if (r[0] > r[2])
            std::swap(r[0], r[2]);
        if (r[1] > r[3])
            std::swap(r[1], r[3]);
        return r;
    };
    media = norm(media);
    std::vector<double> box = media;
    if (!crop.empty()) {
        crop = norm(crop);
        box = {std::max(media[0], crop[0]), std::max(media[1], crop[1]), std::min(media[2], crop[2]),
               std::min(media[3], crop[3])};
        if (box[2] - box[0] < 1 || box[3] - box[1] < 1)
            box = media;
    }
    for (int k = 0; k < 4; ++k)
        pg.box[k] = box[size_t(k)];
    rotate %= 360;
    if (rotate < 0)
        rotate += 360;
    pg.rotate = (rotate / 90) * 90;
    pg.resources = inheritedRes;
    pg.hasResources = hasRes;
    pages.push_back(pg);
}

void File::CollectPages() {
    pages.clear();
    Obj root = trailer.Get("Root") ? Resolve(*trailer.Get("Root")) : Obj();
    if (!root.IsDict())
        return;
    const Obj* p = root.Get("Pages");
    if (!p)
        return;
    std::vector<int> seen;
    WalkPages(*p, Obj(), false, {}, {}, 0, 0, seen);
}

bool File::Load(std::string bytes, std::string* error) {
    bytes_ = std::move(bytes);
    auto fail = [&](const char* msg) {
        if (error)
            *error = msg;
        return false;
    };
    if (bytes_.find("%PDF") == std::string::npos || bytes_.find("%PDF") > 1024)
        return fail("Ce fichier n'est pas un PDF.");
    std::string_view b = bytes_;
    size_t tailFrom = b.size() > 4096 ? b.size() - 4096 : 0;
    size_t sx = FindLast(b, "startxref");
    bool ok = false;
    if (sx != std::string_view::npos && sx >= tailFrom / 2) {
        Parser p(bytes_, sx + 9);
        long long off;
        if (p.ReadInt(off)) {
            lastXref = off;
            ok = ReadXrefChain(off);
            if (ok) {
                Parser q(bytes_, size_t(off));
                xrefStream = !q.Keyword("xref");
            }
        }
    }
    if (ok) {
        CollectPages();
        if (pages.empty())
            ok = false;
    }
    if (!ok) {
        if (!Rebuild())
            return fail("Structure du PDF illisible.");
        CollectPages();
        if (pages.empty())
            return fail("Aucune page trouvée dans le PDF.");
    }
    encrypted = trailer.Get("Encrypt") != nullptr;
    int maxNum = xref_.empty() ? 0 : xref_.rbegin()->first;
    const Obj* sz = trailer.Get("Size");
    size = std::max(maxNum + 1, sz && sz->IsNum() ? int(sz->Num()) : 0);
    return true;
}

} // namespace encre::pdf
