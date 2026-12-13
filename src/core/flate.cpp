// Inflate inspiré de « puff » (zlib, domaine public) et deflate minimal à Huffman fixe.
#include "core/flate.h"

#include <cstring>
#include <vector>

namespace encre::flate {
namespace {

constexpr short kLenBase[29] = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
constexpr short kLenExtra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
constexpr short kDistBase[30] = {1,   2,   3,   4,   5,   7,    9,    13,   17,   25,   33,   49,   65,    97,    129,
                                 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
constexpr short kDistExtra[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

struct In {
    const uint8_t* p;
    size_t size, pos = 0;
    uint32_t buf = 0;
    int cnt = 0;
    bool err = false;

    int Bits(int need) {
        uint32_t val = buf;
        while (cnt < need) {
            if (pos >= size) {
                err = true;
                return 0;
            }
            val |= uint32_t(p[pos++]) << cnt;
            cnt += 8;
        }
        buf = need == 32 ? 0 : val >> need;
        cnt -= need;
        return int(val & ((1u << need) - 1));
    }
};

struct Huff {
    short count[16];
    short symbol[288];
};

int Decode(In& s, const Huff& h) {
    int code = 0, first = 0, index = 0;
    for (int len = 1; len <= 15; ++len) {
        code |= s.Bits(1);
        if (s.err)
            return -1;
        int count = h.count[len];
        if (code - count < first)
            return h.symbol[index + (code - first)];
        index += count;
        first += count;
        first <<= 1;
        code <<= 1;
    }
    return -1;
}

int Construct(Huff& h, const short* length, int n) {
    std::memset(h.count, 0, sizeof(h.count));
    for (int i = 0; i < n; ++i)
        h.count[length[i]]++;
    if (h.count[0] == n)
        return 0;
    int left = 1;
    for (int len = 1; len <= 15; ++len) {
        left <<= 1;
        left -= h.count[len];
        if (left < 0)
            return left;
    }
    short offs[16];
    offs[1] = 0;
    for (int len = 1; len < 15; ++len)
        offs[len + 1] = short(offs[len] + h.count[len]);
    for (int i = 0; i < n; ++i)
        if (length[i] != 0)
            h.symbol[offs[length[i]]++] = short(i);
    return left;
}

bool Codes(In& s, std::string& out, const Huff& lencode, const Huff& distcode) {
    for (;;) {
        int symbol = Decode(s, lencode);
        if (symbol < 0)
            return false;
        if (symbol < 256) {
            out.push_back(char(symbol));
        } else if (symbol == 256) {
            return true;
        } else {
            symbol -= 257;
            if (symbol >= 29)
                return false;
            int len = kLenBase[symbol] + s.Bits(kLenExtra[symbol]);
            int dsym = Decode(s, distcode);
            if (dsym < 0 || dsym >= 30)
                return false;
            size_t dist = size_t(kDistBase[dsym] + s.Bits(kDistExtra[dsym]));
            if (s.err || dist > out.size())
                return false;
            size_t from = out.size() - dist;
            for (int i = 0; i < len; ++i)
                out.push_back(out[from + i]);
        }
    }
}

bool Stored(In& s, std::string& out) {
    s.buf = 0;
    s.cnt = 0;
    if (s.pos + 4 > s.size)
        return false;
    unsigned len = s.p[s.pos] | (s.p[s.pos + 1] << 8);
    unsigned nlen = s.p[s.pos + 2] | (s.p[s.pos + 3] << 8);
    s.pos += 4;
    if (len != (~nlen & 0xffff))
        return false;
    size_t avail = s.size - s.pos;
    size_t take = len < avail ? len : avail;
    out.append(reinterpret_cast<const char*>(s.p + s.pos), take);
    s.pos += take;
    return take == len;
}

bool Fixed(In& s, std::string& out) {
    static Huff lencode, distcode;
    static bool ready = false;
    if (!ready) {
        short lengths[288];
        int i = 0;
        for (; i < 144; ++i)
            lengths[i] = 8;
        for (; i < 256; ++i)
            lengths[i] = 9;
        for (; i < 280; ++i)
            lengths[i] = 7;
        for (; i < 288; ++i)
            lengths[i] = 8;
        Construct(lencode, lengths, 288);
        for (i = 0; i < 30; ++i)
            lengths[i] = 5;
        Construct(distcode, lengths, 30);
        ready = true;
    }
    return Codes(s, out, lencode, distcode);
}

bool Dynamic(In& s, std::string& out) {
    static const short order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    short lengths[320];
    int nlen = s.Bits(5) + 257, ndist = s.Bits(5) + 1, ncode = s.Bits(4) + 4;
    if (s.err || nlen > 286 || ndist > 30)
        return false;
    int index = 0;
    for (; index < ncode; ++index)
        lengths[order[index]] = short(s.Bits(3));
    for (; index < 19; ++index)
        lengths[order[index]] = 0;
    Huff lencode, distcode;
    if (Construct(lencode, lengths, 19) != 0)
        return false;
    index = 0;
    while (index < nlen + ndist) {
        int symbol = Decode(s, lencode);
        if (symbol < 0)
            return false;
        if (symbol < 16) {
            lengths[index++] = short(symbol);
        } else {
            short len = 0;
            int rep;
            if (symbol == 16) {
                if (index == 0)
                    return false;
                len = lengths[index - 1];
                rep = 3 + s.Bits(2);
            } else if (symbol == 17) {
                rep = 3 + s.Bits(3);
            } else {
                rep = 11 + s.Bits(7);
            }
            if (s.err || index + rep > nlen + ndist)
                return false;
            while (rep--)
                lengths[index++] = len;
        }
    }
    if (lengths[256] == 0)
        return false;
    int err = Construct(lencode, lengths, nlen);
    if (err < 0 || (err > 0 && nlen - lencode.count[0] != 1))
        return false;
    err = Construct(distcode, lengths + nlen, ndist);
    if (err < 0 || (err > 0 && ndist - distcode.count[0] != 1))
        return false;
    return Codes(s, out, lencode, distcode);
}

// ---- Écriture ----

struct BitOut {
    std::string& out;
    uint32_t buf = 0;
    int cnt = 0;
    void Put(uint32_t value, int bits) {
        buf |= value << cnt;
        cnt += bits;
        while (cnt >= 8) {
            out.push_back(char(buf & 0xff));
            buf >>= 8;
            cnt -= 8;
        }
    }
    void Huff(uint32_t code, int len) { // les codes Huffman s'écrivent bit de poids fort d'abord
        uint32_t rev = 0;
        for (int i = 0; i < len; ++i)
            rev |= ((code >> i) & 1) << (len - 1 - i);
        Put(rev, len);
    }
    void Flush() {
        if (cnt > 0)
            out.push_back(char(buf & 0xff));
        buf = 0;
        cnt = 0;
    }
};

void Literal(BitOut& b, int sym) {
    if (sym < 144)
        b.Huff(0x30 + sym, 8);
    else if (sym < 256)
        b.Huff(0x190 + sym - 144, 9);
    else if (sym < 280)
        b.Huff(sym - 256, 7);
    else
        b.Huff(0xC0 + sym - 280, 8);
}

void Match(BitOut& b, int len, int dist) {
    int li = 28;
    while (kLenBase[li] > len)
        --li;
    Literal(b, 257 + li);
    if (kLenExtra[li])
        b.Put(uint32_t(len - kLenBase[li]), kLenExtra[li]);
    int di = 29;
    while (kDistBase[di] > dist)
        --di;
    b.Huff(uint32_t(di), 5);
    if (kDistExtra[di])
        b.Put(uint32_t(dist - kDistBase[di]), kDistExtra[di]);
}

} // namespace

bool Inflate(std::string_view data, std::string& out) {
    out.clear();
    In s{reinterpret_cast<const uint8_t*>(data.data()), data.size()};
    if (data.size() >= 2) {
        uint8_t b0 = uint8_t(data[0]), b1 = uint8_t(data[1]);
        if ((b0 & 0x0f) == 8 && ((b0 << 8) | b1) % 31 == 0)
            s.pos = 2;
    }
    out.reserve(data.size() * 4);
    for (;;) {
        int last = s.Bits(1);
        int type = s.Bits(2);
        if (s.err)
            return false;
        bool ok = type == 0 ? Stored(s, out) : type == 1 ? Fixed(s, out) : type == 2 ? Dynamic(s, out) : false;
        if (!ok)
            return false;
        if (last)
            return true;
    }
}

std::string Deflate(std::string_view in) {
    std::string out;
    out.reserve(in.size() / 2 + 64);
    out.push_back(char(0x78));
    out.push_back(char(0x9C));
    BitOut b{out};
    b.Put(1, 1); // dernier bloc
    b.Put(1, 2); // Huffman fixe

    constexpr int kHashBits = 15, kWindow = 32768, kMaxChain = 48;
    std::vector<int> head(1 << kHashBits, -1), prev(kWindow, -1);
    const auto* p = reinterpret_cast<const uint8_t*>(in.data());
    const int n = int(in.size());
    auto hash = [&](int i) { return ((p[i] << 10) ^ (p[i + 1] << 5) ^ p[i + 2]) & ((1 << kHashBits) - 1); };
    auto insert = [&](int i) {
        if (i + 2 < n) {
            int h = hash(i);
            prev[i & (kWindow - 1)] = head[h];
            head[h] = i;
        }
    };
    int i = 0;
    while (i < n) {
        int bestLen = 0, bestDist = 0;
        if (i + 2 < n) {
            int cand = head[hash(i)];
            int chain = kMaxChain;
            int maxLen = n - i < 258 ? n - i : 258;
            while (cand >= 0 && i - cand <= kWindow - 1 && chain-- > 0) {
                if (p[cand + bestLen] == p[i + bestLen]) {
                    int l = 0;
                    while (l < maxLen && p[cand + l] == p[i + l])
                        ++l;
                    if (l > bestLen) {
                        bestLen = l;
                        bestDist = i - cand;
                        if (l == maxLen)
                            break;
                    }
                }
                int next = prev[cand & (kWindow - 1)];
                if (next >= cand)
                    break;
                cand = next;
            }
        }
        if (bestLen >= 3) {
            Match(b, bestLen, bestDist);
            for (int k = 0; k < bestLen; ++k)
                insert(i + k);
            i += bestLen;
        } else {
            Literal(b, p[i]);
            insert(i);
            ++i;
        }
    }
    Literal(b, 256);
    b.Flush();
    uint32_t a = 1, c = 0;
    for (int k = 0; k < n; ++k) {
        a = (a + p[k]) % 65521;
        c = (c + a) % 65521;
    }
    uint32_t adler = (c << 16) | a;
    for (int s = 24; s >= 0; s -= 8)
        out.push_back(char((adler >> s) & 0xff));
    return out;
}

} // namespace encre::flate
