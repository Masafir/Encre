#include "core/export.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <map>

#include "core/flate.h"
#include "core/pdf.h"
#include "core/text.h"

namespace encre {
namespace {

using pdf::Num;
using pdf::Obj;

// ---------------------------------------------------------------------------------------------
// Objets écrits

struct Out {
    int next = 1;
    std::vector<std::pair<int, std::string>> objects; // numéro, corps sérialisé (sans « n 0 obj »)
    std::map<int, int> slots;                         // numéros réservés → index dans objects

    int Reserve() {
        int n = next++;
        slots[n] = int(objects.size());
        objects.push_back({n, std::string()});
        return n;
    }
    void Set(int n, const Obj& o) {
        std::string s;
        pdf::Write(o, s);
        objects[size_t(slots[n])].second = std::move(s);
    }
    int Add(const Obj& o) {
        int n = Reserve();
        Set(n, o);
        return n;
    }
};

Obj Stream(Obj dict, std::string data, bool compress = true) {
    dict.t = pdf::T::Stream;
    if (compress && data.size() > 64) {
        std::string z = flate::Deflate(data);
        if (z.size() < data.size()) {
            dict.Set("Filter", Obj::Name("FlateDecode"));
            data = std::move(z);
        }
    }
    dict.data = std::move(data);
    return dict;
}

Obj NumArray(std::initializer_list<double> v) {
    Obj a = Obj::Array();
    for (double x : v)
        a.a.push_back(Obj::Real(x));
    return a;
}

std::string Rgb(uint32_t c) {
    return Num(((c >> 16) & 255) / 255.0) + " " + Num(((c >> 8) & 255) / 255.0) + " " + Num((c & 255) / 255.0);
}

void PathOps(const std::vector<PathCmd>& path, std::string& ops, float dx = 0, float dy = 0) {
    for (const auto& c : path) {
        switch (c.op) {
        case 'M':
            ops += Num(c.v[0] + dx) + " " + Num(c.v[1] + dy) + " m\n";
            break;
        case 'L':
            ops += Num(c.v[0] + dx) + " " + Num(c.v[1] + dy) + " l\n";
            break;
        case 'C':
            ops += Num(c.v[0] + dx) + " " + Num(c.v[1] + dy) + " " + Num(c.v[2] + dx) + " " + Num(c.v[3] + dy) + " " +
                   Num(c.v[4] + dx) + " " + Num(c.v[5] + dy) + " c\n";
            break;
        case 'Z':
            ops += "h\n";
            break;
        }
    }
}

int JpegComponents(const std::string& j) {
    for (size_t i = 2; i + 9 < j.size();) {
        if (uint8_t(j[i]) != 0xFF) {
            ++i;
            continue;
        }
        uint8_t m = uint8_t(j[i + 1]);
        if (m >= 0xC0 && m <= 0xC3)
            return uint8_t(j[i + 9]);
        if (m == 0xD8 || m == 0x01 || (m >= 0xD0 && m <= 0xD7)) {
            i += 2;
            continue;
        }
        size_t len = (uint8_t(j[i + 2]) << 8) | uint8_t(j[i + 3]);
        i += 2 + len;
    }
    return 0;
}

// Ressources et objets partagés entre les pages.
struct Shared {
    Out& out;
    std::map<std::pair<IDWriteFontFace*, uint16_t>, int> glyphs; // 0 = glyphe vide
    std::vector<text::ComPtr<IDWriteFontFace>> keep;
    std::map<const ImageData*, int> images;
    int helvetica = 0;
};

struct PageContent {
    std::string ops;
    std::map<std::string, Obj> xobjects, gstates, fonts;
};

class Builder {
public:
    Builder(Shared& s, PageContent& p) : s_(s), p_(p) {}

    void Element(const encre::Element& e) {
        switch (e.kind) {
        case Kind::Text:
            Text(e);
            break;
        case Kind::Image:
            Image(e);
            break;
        default:
            for (const auto& item : DrawItems(e))
                Item(item);
        }
    }

private:
    std::string GState(float opacity, bool multiply) {
        if (opacity >= 0.999f && !multiply)
            return {};
        int o = int(std::round(std::clamp(opacity, 0.f, 1.f) * 100));
        std::string name = "EnS" + std::to_string(o) + (multiply ? "m" : "");
        if (!p_.gstates.count(name)) {
            Obj g = Obj::Dict();
            g.Set("Type", Obj::Name("ExtGState"));
            g.Set("CA", Obj::Real(o / 100.0));
            g.Set("ca", Obj::Real(o / 100.0));
            if (multiply)
                g.Set("BM", Obj::Name("Multiply"));
            p_.gstates[name] = g;
        }
        return "/" + name + " gs\n";
    }

    void Item(const DrawItem& it) {
        if (it.path.empty() || (!it.fill && !it.stroke))
            return;
        std::string& o = p_.ops;
        o += "q\n" + GState(it.opacity, it.multiply);
        if (it.fill)
            o += Rgb(it.fillColor) + " rg\n";
        if (it.stroke) {
            o += Rgb(it.strokeColor) + " RG\n" + Num(it.width) + " w\n";
            o += it.round ? "1 J 1 j\n" : "0 J 0 j\n";
        }
        PathOps(it.path, o);
        o += it.fill && it.stroke ? "B\n" : it.fill ? "f\n" : "S\n";
        o += "Q\n";
    }

    int GlyphObject(IDWriteFontFace* face, uint16_t glyph, bool sideways) {
        auto key = std::make_pair(face, glyph);
        if (auto it = s_.glyphs.find(key); it != s_.glyphs.end())
            return it->second;
        std::vector<PathCmd> path;
        bool evenOdd = false;
        int num = 0;
        if (text::GlyphOutline(face, glyph, 1000.f, sideways, path, evenOdd) && path.size() > 1) {
            float l = 1e9f, t = 1e9f, r = -1e9f, b = -1e9f;
            for (const auto& c : path) {
                int n = c.op == 'C' ? 3 : c.op == 'Z' ? 0 : 1;
                for (int k = 0; k < n; ++k) {
                    l = std::min(l, c.v[k * 2]);
                    r = std::max(r, c.v[k * 2]);
                    t = std::min(t, c.v[k * 2 + 1]);
                    b = std::max(b, c.v[k * 2 + 1]);
                }
            }
            std::string ops;
            PathOps(path, ops);
            ops += evenOdd ? "f*\n" : "f\n";
            Obj d = Obj::Dict();
            d.Set("Type", Obj::Name("XObject"));
            d.Set("Subtype", Obj::Name("Form"));
            d.Set("BBox", NumArray({std::floor(l) - 2, std::floor(t) - 2, std::ceil(r) + 2, std::ceil(b) + 2}));
            d.Set("Resources", Obj::Dict());
            num = s_.out.Add(Stream(d, ops));
        }
        s_.keep.push_back(face);
        s_.glyphs[key] = num;
        return num;
    }

    void Text(const encre::Element& e) {
        text::Capture cap;
        if (!text::CaptureLayout(e, cap))
            return;
        std::string& o = p_.ops;
        std::string gs = GState(e.opacity, false);
        if (e.hasFill) {
            o += "q\n" + gs + Rgb(e.fill) + " rg\n";
            float pad = e.size * 0.12f;
            o += Num(e.x - pad) + " " + Num(e.y) + " " + Num(e.w + 2 * pad) + " " + Num(e.h) + " re f\nQ\n";
        }
        o += "q\n" + gs + Rgb(e.color) + " rg\n";
        for (const auto& run : cap.runs) {
            float s = run.em / 1000.f;
            for (size_t i = 0; i < run.glyphs.size(); ++i) {
                int num = GlyphObject(run.face.Get(), run.glyphs[i], run.sideways);
                if (!num)
                    continue;
                std::string name = "EnG" + std::to_string(num);
                p_.xobjects[name] = Obj::Ref(num);
                o += "q " + Num(s) + " 0 0 " + Num(s) + " " + Num(e.x + run.pos[i].x) + " " + Num(e.y + run.pos[i].y) +
                     " cm /" + name + " Do Q\n";
            }
        }
        for (const auto& r : cap.rects)
            o += Num(e.x + r.l) + " " + Num(e.y + r.t) + " " + Num(r.r - r.l) + " " + Num(r.b - r.t) + " re f\n";
        o += "Q\n";
        // Calque de texte invisible : le contenu reste sélectionnable et indexable.
        if (!s_.helvetica) {
            Obj f = Obj::Dict();
            f.Set("Type", Obj::Name("Font"));
            f.Set("Subtype", Obj::Name("Type1"));
            f.Set("BaseFont", Obj::Name("Helvetica"));
            f.Set("Encoding", Obj::Name("WinAnsiEncoding"));
            s_.helvetica = s_.out.Add(f);
        }
        p_.fonts["EnF"] = Obj::Ref(s_.helvetica);
        for (const auto& run : cap.runs) {
            if (run.text.empty())
                continue;
            int n = WideCharToMultiByte(1252, WC_NO_BEST_FIT_CHARS, run.text.c_str(), int(run.text.size()), nullptr, 0,
                                        "?", nullptr);
            std::string bytes(size_t(std::max(n, 0)), '\0');
            WideCharToMultiByte(1252, WC_NO_BEST_FIT_CHARS, run.text.c_str(), int(run.text.size()), bytes.data(), n,
                                "?", nullptr);
            float natural = float(run.text.size()) * 0.5f * run.em;
            float tz = natural > 0 ? std::clamp(run.width / natural * 100.f, 10.f, 1000.f) : 100.f;
            std::string str;
            pdf::Write(Obj::Str(bytes), str);
            o += "BT 3 Tr /EnF 1 Tf " + Num(tz) + " Tz " + Num(run.em) + " 0 0 " + Num(-run.em) + " " +
                 Num(e.x + run.x) + " " + Num(e.y + run.y) + " Tm " + str + " Tj ET\n";
        }
    }

    void Image(const encre::Element& e) {
        if (!e.image)
            return;
        const ImageData& img = *e.image;
        int num;
        if (auto it = s_.images.find(&img); it != s_.images.end()) {
            num = it->second;
        } else {
            Obj d = Obj::Dict();
            d.Set("Type", Obj::Name("XObject"));
            d.Set("Subtype", Obj::Name("Image"));
            d.Set("Width", Obj::Int(img.w));
            d.Set("Height", Obj::Int(img.h));
            d.Set("BitsPerComponent", Obj::Int(8));
            int comps = img.jpeg && !img.alpha ? JpegComponents(img.encoded) : 0;
            if (comps == 1 || comps == 3) {
                d.Set("ColorSpace", Obj::Name(comps == 1 ? "DeviceGray" : "DeviceRGB"));
                d.Set("Filter", Obj::Name("DCTDecode"));
                d.t = pdf::T::Stream;
                d.data = img.encoded;
            } else {
                std::string rgb, alpha;
                rgb.reserve(size_t(img.w) * img.h * 3);
                for (size_t i = 0; i + 3 < img.bgra.size(); i += 4) {
                    rgb += char(img.bgra[i + 2]);
                    rgb += char(img.bgra[i + 1]);
                    rgb += char(img.bgra[i]);
                    alpha += char(img.bgra[i + 3]);
                }
                d.Set("ColorSpace", Obj::Name("DeviceRGB"));
                if (img.alpha) {
                    Obj m = Obj::Dict();
                    m.Set("Type", Obj::Name("XObject"));
                    m.Set("Subtype", Obj::Name("Image"));
                    m.Set("Width", Obj::Int(img.w));
                    m.Set("Height", Obj::Int(img.h));
                    m.Set("BitsPerComponent", Obj::Int(8));
                    m.Set("ColorSpace", Obj::Name("DeviceGray"));
                    d.Set("SMask", Obj::Ref(s_.out.Add(Stream(m, alpha))));
                }
                d = Stream(d, rgb);
            }
            num = s_.out.Add(d);
            s_.images[&img] = num;
        }
        std::string name = "EnI" + std::to_string(num);
        p_.xobjects[name] = Obj::Ref(num);
        Box b = Bounds(e);
        p_.ops += "q\n" + GState(e.opacity, false) + Num(b.r - b.l) + " 0 0 " + Num(-(b.b - b.t)) + " " + Num(b.l) +
                  " " + Num(b.b) + " cm /" + name + " Do\nQ\n";
    }

    Shared& s_;
    PageContent& p_;
};

// Matrice : coordonnées d'affichage (points, origine en haut à gauche) → espace de la page PDF.
std::string PageMatrix(const pdf::Page& p, const PageSize& disp) {
    double x0 = p.box[0], y0 = p.box[1], x1 = p.box[2], y1 = p.box[3];
    std::string m;
    switch (p.rotate) {
    case 90: m = "0 1 1 0 " + Num(x0) + " " + Num(y0); break;
    case 180: m = "-1 0 0 1 " + Num(x1) + " " + Num(y0); break;
    case 270: m = "0 -1 -1 0 " + Num(x1) + " " + Num(y1); break;
    default: m = "1 0 0 -1 " + Num(x0) + " " + Num(y1); break;
    }
    m += " cm\n";
    double kx = disp.w > 0 ? p.Width() / disp.w : 1, ky = disp.h > 0 ? p.Height() / disp.h : 1;
    if (std::fabs(kx - 1) > 1e-4 || std::fabs(ky - 1) > 1e-4)
        m += Num(kx) + " 0 0 " + Num(ky) + " 0 0 cm\n";
    return m;
}

void Merge(Obj& resources, const char* category, const std::map<std::string, Obj>& entries, pdf::File* file) {
    if (entries.empty())
        return;
    Obj sub;
    if (const Obj* existing = resources.Get(category))
        sub = file ? file->Resolve(*existing) : *existing;
    if (sub.t != pdf::T::Dict)
        sub = Obj::Dict();
    for (const auto& [name, value] : entries)
        sub.Set(name, value);
    resources.Set(category, sub);
}

std::string Serialize(int num, const std::string& body) {
    return std::to_string(num) + " 0 obj\n" + body + "\nendobj\n";
}

bool Incremental(const std::string& base, const std::vector<Element>& elements, const std::vector<PageSize>& pages,
                 ExportResult& res) {
    pdf::File file;
    if (!file.Load(base) || file.encrypted || file.pages.size() != pages.size())
        return false;
    Out out;
    out.next = file.size;
    Shared shared{out};
    std::vector<std::pair<int, std::string>> rewritten; // pages modifiées (numéro, génération incluse)
    std::vector<int> rewrittenGen;

    for (size_t pi = 0; pi < file.pages.size(); ++pi) {
        std::vector<const Element*> mine;
        for (const auto& e : elements)
            if (e.page == int(pi))
                mine.push_back(&e);
        if (mine.empty())
            continue;
        const pdf::Page& pg = file.pages[pi];
        PageContent content;
        Builder b(shared, content);
        for (const auto* e : mine)
            b.Element(*e);
        if (content.ops.empty())
            continue;
        Obj page = file.Object(pg.num);
        if (!page.IsDict())
            return false;
        page.t = pdf::T::Dict;
        page.data.clear();

        Obj resources = pg.hasResources ? file.Resolve(pg.resources) : Obj::Dict();
        if (resources.t != pdf::T::Dict)
            resources = Obj::Dict();
        Merge(resources, "XObject", content.xobjects, &file);
        Merge(resources, "ExtGState", content.gstates, &file);
        Merge(resources, "Font", content.fonts, &file);
        page.Set("Resources", resources);

        int pre = out.Add(Stream(Obj::Dict(), "q\n", false));
        std::string ops = "Q\nq\n" + PageMatrix(pg, pages[pi]) + content.ops + "Q\n";
        int post = out.Add(Stream(Obj::Dict(), ops));
        Obj contents = Obj::Array({Obj::Ref(pre)});
        if (const Obj* c = page.Get("Contents")) {
            Obj resolved = file.Resolve(*c);
            if (resolved.t == pdf::T::Array)
                for (const auto& item : resolved.a)
                    contents.a.push_back(item);
            else if (c->t == pdf::T::Ref)
                contents.a.push_back(*c);
        }
        contents.a.push_back(Obj::Ref(post));
        page.Set("Contents", contents);
        std::string body;
        pdf::Write(page, body);
        rewritten.push_back({pg.num, body});
        rewrittenGen.push_back(pg.gen);
    }

    // Projet Encre, pour rouvrir le fichier en conservant les éléments modifiables.
    Obj data = Obj::Dict();
    data.Set("Type", Obj::Name("EncreProject"));
    int dataNum = out.Add(Stream(data, SaveProject(elements)));

    std::string pdfOut = base;
    long long baseLen = (long long)base.size();
    if (pdfOut.empty() || pdfOut.back() != '\n')
        pdfOut += '\n';
    struct Written {
        int num, gen;
        long long off;
    };
    std::vector<Written> written;
    for (size_t k = 0; k < rewritten.size(); ++k) {
        written.push_back({rewritten[k].first, rewrittenGen[k], (long long)pdfOut.size()});
        pdfOut += std::to_string(rewritten[k].first) + " " + std::to_string(rewrittenGen[k]) + " obj\n" +
                  rewritten[k].second + "\nendobj\n";
    }
    for (const auto& [num, body] : out.objects) {
        written.push_back({num, 0, (long long)pdfOut.size()});
        pdfOut += Serialize(num, body);
    }

    Obj trailer = Obj::Dict();
    for (const char* key : {"Root", "Info", "ID"})
        if (const Obj* v = file.trailer.Get(key))
            trailer.Set(key, *v);
    trailer.Set("EncreBase", Obj::Int(baseLen));
    trailer.Set("EncreData", Obj::Ref(dataNum));
    bool full = file.repaired; // table d'origine invalide : on réécrit une table complète
    if (!full)
        trailer.Set("Prev", Obj::Int(file.lastXref));

    if (file.xrefStream || full) {
        int xnum = out.next++;
        long long xoff = (long long)pdfOut.size();
        written.push_back({xnum, 0, xoff});
        struct Row {
            int num;
            uint8_t type;
            long long a;
            int b;
        };
        std::map<int, Row> rows;
        if (full) {
            rows[0] = {0, 0, 0, 65535};
            for (const auto& [num, e] : file.Entries())
                if (e.type == 1 || e.type == 2)
                    rows[num] = {num, e.type, e.off, e.type == 1 ? 0 : e.gen};
        }
        for (const auto& w : written)
            rows[w.num] = {w.num, 1, w.off, w.gen};
        std::string bin;
        Obj index = Obj::Array();
        int runStart = -1, runLen = 0;
        for (const auto& [num, r] : rows) {
            if (runStart >= 0 && num == runStart + runLen) {
                ++runLen;
            } else {
                if (runStart >= 0) {
                    index.a.push_back(Obj::Int(runStart));
                    index.a.push_back(Obj::Int(runLen));
                }
                runStart = num;
                runLen = 1;
            }
            bin += char(r.type);
            for (int s = 24; s >= 0; s -= 8)
                bin += char((r.a >> s) & 0xff);
            bin += char((r.b >> 8) & 0xff);
            bin += char(r.b & 0xff);
        }
        if (runStart >= 0) {
            index.a.push_back(Obj::Int(runStart));
            index.a.push_back(Obj::Int(runLen));
        }
        trailer.Set("Type", Obj::Name("XRef"));
        trailer.Set("Size", Obj::Int(std::max(out.next, file.size)));
        trailer.Set("W", Obj::Array({Obj::Int(1), Obj::Int(4), Obj::Int(2)}));
        trailer.Set("Index", index);
        Obj x = Stream(trailer, bin);
        std::string body;
        pdf::Write(x, body);
        pdfOut += Serialize(xnum, body);
        pdfOut += "startxref\n" + std::to_string(xoff) + "\n%%EOF\n";
    } else {
        std::sort(written.begin(), written.end(), [](const Written& a, const Written& b) { return a.num < b.num; });
        long long xoff = (long long)pdfOut.size();
        pdfOut += "xref\n";
        for (size_t k = 0; k < written.size();) {
            size_t j = k;
            while (j + 1 < written.size() && written[j + 1].num == written[j].num + 1)
                ++j;
            pdfOut += std::to_string(written[k].num) + " " + std::to_string(j - k + 1) + "\n";
            for (size_t m = k; m <= j; ++m) {
                char line[32];
                snprintf(line, sizeof(line), "%010lld %05d n\r\n", written[m].off, written[m].gen);
                pdfOut += line;
            }
            k = j + 1;
        }
        trailer.Set("Size", Obj::Int(std::max(out.next, file.size)));
        std::string body;
        pdf::Write(trailer, body);
        pdfOut += "trailer\n" + body + "\nstartxref\n" + std::to_string(xoff) + "\n%%EOF\n";
    }
    res.bytes = std::move(pdfOut);
    res.ok = true;
    return true;
}

bool Rasterized(const std::vector<Element>& elements, const std::vector<PageSize>& pages, const RasterFn& raster,
                ExportResult& res) {
    Out out;
    out.next = 1;
    int catalog = out.Reserve();
    int pagesNum = out.Reserve();
    Shared shared{out};
    Obj kids = Obj::Array();
    for (size_t pi = 0; pi < pages.size(); ++pi) {
        float W = pages[pi].w, H = pages[pi].h;
        int target = int(std::clamp(W / 72.f * 200.f, 400.f, 2600.f));
        std::string jpeg;
        int pw = 0, ph = 0;
        if (!raster || !raster(int(pi), target, jpeg, pw, ph) || jpeg.empty())
            return false;
        Obj img = Obj::Dict();
        img.Set("Type", Obj::Name("XObject"));
        img.Set("Subtype", Obj::Name("Image"));
        img.Set("Width", Obj::Int(pw));
        img.Set("Height", Obj::Int(ph));
        img.Set("BitsPerComponent", Obj::Int(8));
        img.Set("ColorSpace", Obj::Name(JpegComponents(jpeg) == 1 ? "DeviceGray" : "DeviceRGB"));
        img.Set("Filter", Obj::Name("DCTDecode"));
        img.t = pdf::T::Stream;
        img.data = std::move(jpeg);
        int imgNum = out.Add(img);

        PageContent content;
        content.xobjects["EnBg"] = Obj::Ref(imgNum);
        Builder b(shared, content);
        for (const auto& e : elements)
            if (e.page == int(pi))
                b.Element(e);
        std::string ops = "q " + Num(W) + " 0 0 " + Num(H) + " 0 0 cm /EnBg Do Q\nq 1 0 0 -1 0 " + Num(H) + " cm\n" +
                          content.ops + "Q\n";
        int contentNum = out.Add(Stream(Obj::Dict(), ops));
        Obj res2 = Obj::Dict();
        Merge(res2, "XObject", content.xobjects, nullptr);
        Merge(res2, "ExtGState", content.gstates, nullptr);
        Merge(res2, "Font", content.fonts, nullptr);
        Obj page = Obj::Dict();
        page.Set("Type", Obj::Name("Page"));
        page.Set("Parent", Obj::Ref(pagesNum));
        page.Set("MediaBox", NumArray({0, 0, W, H}));
        page.Set("Resources", res2);
        page.Set("Contents", Obj::Ref(contentNum));
        kids.a.push_back(Obj::Ref(out.Add(page)));
    }
    Obj pagesObj = Obj::Dict();
    pagesObj.Set("Type", Obj::Name("Pages"));
    pagesObj.Set("Count", Obj::Int((long long)pages.size()));
    pagesObj.Set("Kids", kids);
    out.Set(pagesNum, pagesObj);
    Obj cat = Obj::Dict();
    cat.Set("Type", Obj::Name("Catalog"));
    cat.Set("Pages", Obj::Ref(pagesNum));
    out.Set(catalog, cat);

    std::string pdfOut = "%PDF-1.7\n%\xE2\xE3\xCF\xD3\n";
    std::map<int, long long> offsets;
    for (const auto& [num, body] : out.objects) {
        offsets[num] = (long long)pdfOut.size();
        pdfOut += Serialize(num, body);
    }
    long long xoff = (long long)pdfOut.size();
    pdfOut += "xref\n0 " + std::to_string(out.next) + "\n0000000000 65535 f\r\n";
    for (int n = 1; n < out.next; ++n) {
        char line[32];
        snprintf(line, sizeof(line), "%010lld 00000 n\r\n", offsets[n]);
        pdfOut += line;
    }
    pdfOut += "trailer\n<</Size " + std::to_string(out.next) + "/Root " + std::to_string(catalog) +
              " 0 R>>\nstartxref\n" + std::to_string(xoff) + "\n%%EOF\n";
    res.bytes = std::move(pdfOut);
    res.ok = true;
    res.rasterized = true;
    return true;
}

} // namespace

ExportResult Export(const std::string& base, const std::vector<Element>& elements, const std::vector<PageSize>& pages,
                    const RasterFn& raster, bool forceRaster) {
    ExportResult res;
    if (!forceRaster && Incremental(base, elements, pages, res))
        return res;
    res = ExportResult();
    if (!Rasterized(elements, pages, raster, res))
        res.error = L"Impossible d'écrire le PDF.";
    return res;
}

bool ReadEmbedded(const std::string& bytes, std::string& base, std::vector<Element>& elements) {
    size_t tail = bytes.size() > 8192 ? bytes.size() - 8192 : 0;
    if (bytes.find("/EncreBase", tail) == std::string::npos)
        return false;
    pdf::File file;
    if (!file.Load(bytes))
        return false;
    const Obj* b = file.trailer.Get("EncreBase");
    const Obj* d = file.trailer.Get("EncreData");
    if (!b || !d || !b->IsNum() || d->t != pdf::T::Ref)
        return false;
    long long len = (long long)b->Num();
    if (len <= 0 || size_t(len) > bytes.size())
        return false;
    Obj stream = file.Resolve(*d);
    std::string json;
    if (stream.t != pdf::T::Stream || !file.Decode(stream, json) || !LoadProject(json, elements))
        return false;
    base = bytes.substr(0, size_t(len));
    return true;
}

std::vector<FormField> ReadFormFields(const std::string& bytes, const std::vector<PageSize>& pages) {
    std::vector<FormField> fields;
    pdf::File file;
    if (!file.Load(bytes) || file.encrypted || file.pages.size() != pages.size())
        return fields;
    for (size_t pi = 0; pi < file.pages.size(); ++pi) {
        const pdf::Page& pg = file.pages[pi];
        Obj page = file.Object(pg.num);
        const Obj* annots = page.Get("Annots");
        if (!annots)
            continue;
        Obj list = file.Resolve(*annots);
        if (list.t != pdf::T::Array)
            continue;
        double kx = pg.Width() > 0 ? pages[pi].w / pg.Width() : 1, ky = pg.Height() > 0 ? pages[pi].h / pg.Height() : 1;
        for (const auto& ref : list.a) {
            Obj a = file.Resolve(ref);
            if (!a.IsDict() || !a.Get("Subtype") || !a.Get("Subtype")->IsName("Widget"))
                continue;
            // Type et options peuvent être hérités du champ parent.
            Obj node = a;
            std::string ft;
            long long flags = 0, maxLen = 0;
            bool gotFlags = false;
            std::wstring name;
            for (int depth = 0; depth < 8 && node.IsDict(); ++depth) {
                if (ft.empty())
                    if (const Obj* t = node.Get("FT"); t && t->t == pdf::T::Name)
                        ft = t->s;
                if (!gotFlags)
                    if (const Obj* f = node.Get("Ff"); f && f->IsNum()) {
                        flags = (long long)f->Num();
                        gotFlags = true;
                    }
                if (!maxLen)
                    if (const Obj* m = node.Get("MaxLen"); m && m->IsNum())
                        maxLen = (long long)m->Num();
                if (name.empty())
                    if (const Obj* t = node.Get("T"); t && t->t == pdf::T::Str)
                        name = json::Wide(t->s);
                const Obj* parent = node.Get("Parent");
                if (!parent)
                    break;
                node = file.Resolve(*parent);
            }
            if (ft != "Tx" && ft != "Btn")
                continue;
            if (ft == "Btn" && (flags & (1 << 16))) // bouton poussoir
                continue;
            const Obj* rect = a.Get("Rect");
            if (!rect)
                continue;
            Obj r = file.Resolve(*rect);
            if (r.t != pdf::T::Array || r.a.size() < 4)
                continue;
            double ax0 = std::min(r.a[0].Num(), r.a[2].Num()), ax1 = std::max(r.a[0].Num(), r.a[2].Num());
            double ay0 = std::min(r.a[1].Num(), r.a[3].Num()), ay1 = std::max(r.a[1].Num(), r.a[3].Num());
            double x0 = pg.box[0], y0 = pg.box[1], x1 = pg.box[2], y1 = pg.box[3];
            auto toDisp = [&](double px, double py, double& X, double& Y) {
                switch (pg.rotate) {
                case 90: X = py - y0; Y = px - x0; break;
                case 180: X = x1 - px; Y = py - y0; break;
                case 270: X = y1 - py; Y = x1 - px; break;
                default: X = px - x0; Y = y1 - py; break;
                }
                X *= kx;
                Y *= ky;
            };
            double X1, Y1, X2, Y2;
            toDisp(ax0, ay0, X1, Y1);
            toDisp(ax1, ay1, X2, Y2);
            FormField f;
            f.page = int(pi);
            f.x = float(std::min(X1, X2));
            f.y = float(std::min(Y1, Y2));
            f.w = float(std::fabs(X2 - X1));
            f.h = float(std::fabs(Y2 - Y1));
            if (f.w < 2 || f.h < 2)
                continue;
            f.checkbox = ft == "Btn";
            f.comb = (flags & (1 << 24)) && maxLen > 0;
            f.multiline = flags & (1 << 12);
            f.maxLen = int(maxLen);
            f.name = name;
            fields.push_back(f);
        }
    }
    return fields;
}

} // namespace encre
