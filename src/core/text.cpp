#include "core/text.h"

#include <algorithm>

namespace encre::text {

IDWriteFactory* Factory() {
    static ComPtr<IDWriteFactory> f;
    if (!f)
        DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                            reinterpret_cast<IUnknown**>(f.GetAddressOf()));
    return f.Get();
}

namespace {

bool FontMetrics(const Element& e, DWRITE_FONT_METRICS& m) {
    ComPtr<IDWriteFontCollection> fonts;
    if (FAILED(Factory()->GetSystemFontCollection(&fonts)))
        return false;
    UINT32 index = 0;
    BOOL exists = FALSE;
    if (FAILED(fonts->FindFamilyName(e.font.c_str(), &index, &exists)) || !exists) {
        if (FAILED(fonts->FindFamilyName(L"Arial", &index, &exists)) || !exists)
            return false;
    }
    ComPtr<IDWriteFontFamily> family;
    ComPtr<IDWriteFont> font;
    if (FAILED(fonts->GetFontFamily(index, &family)) ||
        FAILED(family->GetFirstMatchingFont(e.bold ? DWRITE_FONT_WEIGHT_BOLD : DWRITE_FONT_WEIGHT_NORMAL,
                                            DWRITE_FONT_STRETCH_NORMAL,
                                            e.italic ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL, &font)))
        return false;
    font->GetMetrics(&m);
    return m.designUnitsPerEm > 0;
}

} // namespace

ComPtr<IDWriteTextLayout> Layout(const Element& e) {
    ComPtr<IDWriteTextFormat> format;
    float size = std::max(1.f, e.size);
    if (FAILED(Factory()->CreateTextFormat(e.font.c_str(), nullptr,
                                           e.bold ? DWRITE_FONT_WEIGHT_BOLD : DWRITE_FONT_WEIGHT_NORMAL,
                                           e.italic ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL,
                                           DWRITE_FONT_STRETCH_NORMAL, size, L"fr-fr", &format)))
        return nullptr;
    format->SetWordWrapping(e.autoWidth ? DWRITE_WORD_WRAPPING_NO_WRAP : DWRITE_WORD_WRAPPING_WRAP);
    format->SetTextAlignment(e.autoWidth ? DWRITE_TEXT_ALIGNMENT_LEADING
                             : e.align == 1 ? DWRITE_TEXT_ALIGNMENT_CENTER
                             : e.align == 2 ? DWRITE_TEXT_ALIGNMENT_TRAILING
                                            : DWRITE_TEXT_ALIGNMENT_LEADING);
    if (e.leading != 1.f) {
        DWRITE_FONT_METRICS m{};
        if (FontMetrics(e, m)) {
            float du = float(m.designUnitsPerEm);
            float natural = (m.ascent + m.descent + m.lineGap) / du * size;
            float line = natural * std::max(0.5f, e.leading);
            float baseline = m.ascent / du * size + (line - natural) / 2;
            format->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, line, std::max(0.f, baseline));
        }
    }
    float maxW = e.autoWidth ? 20000.f : std::max(4.f, e.w);
    ComPtr<IDWriteTextLayout> layout;
    if (FAILED(Factory()->CreateTextLayout(e.text.c_str(), UINT32(e.text.size()), format.Get(), maxW, 20000.f,
                                           &layout)))
        return nullptr;
    DWRITE_TEXT_RANGE all{0, UINT32(std::max<size_t>(e.text.size(), 1))};
    if (e.underline)
        layout->SetUnderline(TRUE, all);
    if (e.strike)
        layout->SetStrikethrough(TRUE, all);
    if (e.spacing != 0.f) {
        ComPtr<IDWriteTextLayout1> l1;
        if (SUCCEEDED(layout.As(&l1)))
            l1->SetCharacterSpacing(0, e.spacing, 0, all);
    }
    return layout;
}

void Measure(Element& e) {
    auto layout = Layout(e);
    if (!layout)
        return;
    DWRITE_TEXT_METRICS m{};
    layout->GetMetrics(&m);
    if (e.autoWidth)
        e.w = std::max(m.widthIncludingTrailingWhitespace, e.size * 0.4f);
    e.h = std::max(m.height, e.size * 0.8f);
}

float FirstBaseline(const Element& e) {
    auto layout = Layout(e);
    if (!layout)
        return e.size * 0.8f;
    DWRITE_LINE_METRICS lm[1];
    UINT32 count = 0;
    layout->GetLineMetrics(lm, 1, &count);
    return count ? lm[0].baseline : e.size * 0.8f;
}

namespace {

class Capturer : public IDWriteTextRenderer {
public:
    explicit Capturer(Capture& c) : c_(c) {}
    // IUnknown (objet sur la pile : pas de comptage réel)
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** out) override {
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IDWritePixelSnapping) || riid == __uuidof(IDWriteTextRenderer)) {
            *out = this;
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override {
        return 1;
    }
    ULONG STDMETHODCALLTYPE Release() override {
        return 1;
    }
    HRESULT STDMETHODCALLTYPE IsPixelSnappingDisabled(void*, BOOL* disabled) override {
        *disabled = TRUE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetCurrentTransform(void*, DWRITE_MATRIX* m) override {
        *m = DWRITE_MATRIX{1, 0, 0, 1, 0, 0};
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetPixelsPerDip(void*, FLOAT* p) override {
        *p = 1.f;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DrawGlyphRun(void*, FLOAT x, FLOAT y, DWRITE_MEASURING_MODE,
                                           const DWRITE_GLYPH_RUN* run, const DWRITE_GLYPH_RUN_DESCRIPTION* desc,
                                           IUnknown*) override {
        Run r;
        r.face = run->fontFace;
        r.em = run->fontEmSize;
        r.sideways = run->isSideways;
        r.x = x;
        r.y = y;
        bool rtl = run->bidiLevel & 1;
        float pen = x;
        for (UINT32 i = 0; i < run->glyphCount; ++i) {
            float adv = run->glyphAdvances ? run->glyphAdvances[i] : 0.f;
            float dx = run->glyphOffsets ? run->glyphOffsets[i].advanceOffset : 0.f;
            float dy = run->glyphOffsets ? run->glyphOffsets[i].ascenderOffset : 0.f;
            if (rtl)
                pen -= adv;
            r.glyphs.push_back(run->glyphIndices[i]);
            r.pos.push_back({pen + (rtl ? -dx : dx), y - dy});
            if (!rtl)
                pen += adv;
            r.width += adv;
        }
        if (desc && desc->string)
            r.text.assign(desc->string, desc->stringLength);
        c_.runs.push_back(std::move(r));
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DrawUnderline(void*, FLOAT x, FLOAT y, const DWRITE_UNDERLINE* u, IUnknown*) override {
        c_.rects.push_back({x, y + u->offset, x + u->width, y + u->offset + u->thickness});
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DrawStrikethrough(void*, FLOAT x, FLOAT y, const DWRITE_STRIKETHROUGH* s,
                                                IUnknown*) override {
        c_.rects.push_back({x, y + s->offset, x + s->width, y + s->offset + s->thickness});
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DrawInlineObject(void*, FLOAT, FLOAT, IDWriteInlineObject*, BOOL, BOOL,
                                               IUnknown*) override {
        return S_OK;
    }

private:
    Capture& c_;
};

class OutlineSink : public IDWriteGeometrySink {
public:
    explicit OutlineSink(std::vector<PathCmd>& out) : out_(out) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** out) override {
        if (riid == __uuidof(IUnknown) || riid == __uuidof(ID2D1SimplifiedGeometrySink)) {
            *out = this;
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override {
        return 1;
    }
    ULONG STDMETHODCALLTYPE Release() override {
        return 1;
    }
    void STDMETHODCALLTYPE SetFillMode(D2D1_FILL_MODE mode) override {
        evenOdd = mode == D2D1_FILL_MODE_ALTERNATE;
    }
    void STDMETHODCALLTYPE SetSegmentFlags(D2D1_PATH_SEGMENT) override {}
    void STDMETHODCALLTYPE BeginFigure(D2D1_POINT_2F p, D2D1_FIGURE_BEGIN) override {
        out_.push_back({'M', {p.x, p.y}});
    }
    void STDMETHODCALLTYPE AddLines(const D2D1_POINT_2F* pts, UINT32 n) override {
        for (UINT32 i = 0; i < n; ++i)
            out_.push_back({'L', {pts[i].x, pts[i].y}});
    }
    void STDMETHODCALLTYPE AddBeziers(const D2D1_BEZIER_SEGMENT* b, UINT32 n) override {
        for (UINT32 i = 0; i < n; ++i)
            out_.push_back({'C', {b[i].point1.x, b[i].point1.y, b[i].point2.x, b[i].point2.y, b[i].point3.x,
                                  b[i].point3.y}});
    }
    void STDMETHODCALLTYPE EndFigure(D2D1_FIGURE_END) override {
        out_.push_back({'Z', {}});
    }
    HRESULT STDMETHODCALLTYPE Close() override {
        return S_OK;
    }
    bool evenOdd = false;

private:
    std::vector<PathCmd>& out_;
};

} // namespace

bool CaptureLayout(const Element& e, Capture& out) {
    auto layout = Layout(e);
    if (!layout)
        return false;
    Capturer cap(out);
    return SUCCEEDED(layout->Draw(nullptr, &cap, 0, 0));
}

bool GlyphOutline(IDWriteFontFace* face, uint16_t glyph, float em, bool sideways, std::vector<PathCmd>& out,
                  bool& evenOdd) {
    OutlineSink sink(out);
    HRESULT hr = face->GetGlyphRunOutline(em, &glyph, nullptr, nullptr, 1, sideways, FALSE, &sink);
    evenOdd = sink.evenOdd;
    return SUCCEEDED(hr);
}

std::vector<std::wstring> SystemFamilies() {
    std::vector<std::wstring> names;
    ComPtr<IDWriteFontCollection> fonts;
    if (FAILED(Factory()->GetSystemFontCollection(&fonts)))
        return names;
    wchar_t locale[LOCALE_NAME_MAX_LENGTH]{};
    GetUserDefaultLocaleName(locale, LOCALE_NAME_MAX_LENGTH);
    for (UINT32 i = 0; i < fonts->GetFontFamilyCount(); ++i) {
        ComPtr<IDWriteFontFamily> family;
        ComPtr<IDWriteLocalizedStrings> strings;
        if (FAILED(fonts->GetFontFamily(i, &family)) || FAILED(family->GetFamilyNames(&strings)))
            continue;
        UINT32 index = 0;
        BOOL exists = FALSE;
        strings->FindLocaleName(L"en-us", &index, &exists);
        if (!exists)
            strings->FindLocaleName(locale, &index, &exists);
        if (!exists)
            index = 0;
        UINT32 len = 0;
        strings->GetStringLength(index, &len);
        std::wstring name(len + 1, L'\0');
        strings->GetString(index, name.data(), len + 1);
        name.resize(len);
        if (!name.empty() && name[0] != L'@')
            names.push_back(name);
    }
    std::sort(names.begin(), names.end(), [](const std::wstring& a, const std::wstring& b) {
        return CompareStringEx(LOCALE_NAME_USER_DEFAULT, LINGUISTIC_IGNORECASE, a.c_str(), int(a.size()), b.c_str(),
                               int(b.size()), nullptr, nullptr, 0) == CSTR_LESS_THAN;
    });
    names.erase(std::unique(names.begin(), names.end()), names.end());
    return names;
}

bool HasFamily(const std::wstring& name) {
    ComPtr<IDWriteFontCollection> fonts;
    UINT32 index;
    BOOL exists = FALSE;
    return SUCCEEDED(Factory()->GetSystemFontCollection(&fonts)) &&
           SUCCEEDED(fonts->FindFamilyName(name.c_str(), &index, &exists)) && exists;
}

} // namespace encre::text
