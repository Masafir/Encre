// Thème, ressources Direct2D et petits composants de dessin réutilisés partout.
#include <algorithm>
#include <cmath>

#include "core/text.h"
#include "ui/app.h"

namespace encre::ui {

D2D1_COLOR_F Hex(uint32_t rgb, float a) {
    return D2D1::ColorF(rgb, a);
}
D2D1_COLOR_F Rgb(uint32_t rgb, float a) {
    return D2D1::ColorF(rgb & 0xFFFFFF, a);
}
D2D1_COLOR_F WithAlpha(D2D1_COLOR_F c, float a) {
    c.a = a;
    return c;
}
D2D1_RECT_F Rect(float l, float t, float r, float b) {
    return D2D1::RectF(l, t, r, b);
}
D2D1_RECT_F Deflate(D2D1_RECT_F r, float d) {
    return Rect(r.left + d, r.top + d, r.right - d, r.bottom - d);
}
bool Contains(D2D1_RECT_F r, D2D1_POINT_2F p) {
    return p.x >= r.left && p.x < r.right && p.y >= r.top && p.y < r.bottom;
}

ID2D1SolidColorBrush* Brush(D2D1_COLOR_F c) {
    app->brush->SetColor(c);
    app->brush->SetOpacity(1.f);
    return app->brush.Get();
}
void Fill(D2D1_RECT_F r, float radius, D2D1_COLOR_F c) {
    if (radius > 0)
        app->target->FillRoundedRectangle(D2D1::RoundedRect(r, radius, radius), Brush(c));
    else
        app->target->FillRectangle(r, Brush(c));
}
void Stroke(D2D1_RECT_F r, float radius, D2D1_COLOR_F c, float width, ID2D1StrokeStyle* style) {
    float h = width / 2;
    if (radius > 0)
        app->target->DrawRoundedRectangle(D2D1::RoundedRect(Deflate(r, h), radius, radius), Brush(c), width, style);
    else
        app->target->DrawRectangle(Deflate(r, h), Brush(c), width, style);
}
void Text(std::wstring_view s, IDWriteTextFormat* f, D2D1_RECT_F r, D2D1_COLOR_F c, DWRITE_TEXT_ALIGNMENT align) {
    f->SetTextAlignment(align);
    app->target->DrawText(s.data(), UINT32(s.size()), f, r, Brush(c), D2D1_DRAW_TEXT_OPTIONS_CLIP);
    f->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
}
float TextWidth(IDWriteTextFormat* f, std::wstring_view s) {
    ComPtr<IDWriteTextLayout> layout;
    if (FAILED(app->dwrite->CreateTextLayout(s.data(), UINT32(s.size()), f, 4000.f, 100.f, &layout)))
        return 0;
    DWRITE_TEXT_METRICS m{};
    layout->GetMetrics(&m);
    return m.widthIncludingTrailingWhitespace;
}
void Glyph(wchar_t g, D2D1_RECT_F r, D2D1_COLOR_F c, IDWriteTextFormat* f) {
    Text(std::wstring_view(&g, 1), f ? f : app->icon.Get(), r, c, DWRITE_TEXT_ALIGNMENT_CENTER);
}
void AddHit(D2D1_RECT_F r, Action a, int index, std::wstring tip) {
    app->hits.push_back({r, a, index, std::move(tip)});
}
bool Hovered(Action a, int index) {
    return app->hoverAction == a && app->hoverIndex == index;
}

ComPtr<IDWriteTextFormat> MakeFormat(const wchar_t* family, float size, DWRITE_FONT_WEIGHT weight, bool center) {
    ComPtr<IDWriteTextFormat> f;
    app->dwrite->CreateTextFormat(family, nullptr, weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size,
                                  L"fr-fr", &f);
    if (center)
        f->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    f->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
    ComPtr<IDWriteInlineObject> ellipsis;
    app->dwrite->CreateEllipsisTrimmingSign(f.Get(), &ellipsis);
    f->SetTrimming(&trim, ellipsis.Get());
    return f;
}

void CreateResources() {
    D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, app->d2d.GetAddressOf());
    app->dwrite = text::Factory();
    CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&app->wic));
    const wchar_t* ui = text::HasFamily(L"Segoe UI Variable Text") ? L"Segoe UI Variable Text" : L"Segoe UI";
    const wchar_t* icons = text::HasFamily(L"Segoe Fluent Icons") ? L"Segoe Fluent Icons" : L"Segoe MDL2 Assets";
    app->title = MakeFormat(ui, 15.f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    app->body = MakeFormat(ui, 13.f, DWRITE_FONT_WEIGHT_NORMAL);
    app->bodyBold = MakeFormat(ui, 13.f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    app->caption = MakeFormat(ui, 11.5f, DWRITE_FONT_WEIGHT_NORMAL);
    app->captionBold = MakeFormat(ui, 11.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    app->button = MakeFormat(ui, 13.f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    app->big = MakeFormat(ui, 22.f, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    app->icon = MakeFormat(icons, 16.f, DWRITE_FONT_WEIGHT_NORMAL);
    app->iconSmall = MakeFormat(icons, 12.f, DWRITE_FONT_WEIGHT_NORMAL);
    app->iconLarge = MakeFormat(icons, 40.f, DWRITE_FONT_WEIGHT_NORMAL);
    D2D1_STROKE_STYLE_PROPERTIES p = D2D1::StrokeStyleProperties();
    p.dashStyle = D2D1_DASH_STYLE_DASH;
    app->d2d->CreateStrokeStyle(p, nullptr, 0, &app->dashed);
    p = D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND,
                                    D2D1_LINE_JOIN_ROUND);
    app->d2d->CreateStrokeStyle(p, nullptr, 0, &app->roundStroke);
    p = D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT,
                                    D2D1_LINE_JOIN_MITER);
    app->d2d->CreateStrokeStyle(p, nullptr, 0, &app->flatStroke);
}

namespace {
bool SystemUsesDarkTheme() {
    DWORD value = 1, size = sizeof(value);
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                 L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &value, &size);
    return value == 0;
}
void EnableDarkMenus(bool dark) {
    HMODULE ux = LoadLibraryExW(L"uxtheme.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!ux)
        return;
    using SetPreferredAppMode = int(WINAPI*)(int);
    using FlushMenuThemes = void(WINAPI*)();
    auto setMode = reinterpret_cast<SetPreferredAppMode>(GetProcAddress(ux, MAKEINTRESOURCEA(135)));
    auto flush = reinterpret_cast<FlushMenuThemes>(GetProcAddress(ux, MAKEINTRESOURCEA(136)));
    if (setMode)
        setMode(dark ? 2 : 3);
    if (flush)
        flush();
}
} // namespace

void ApplyTheme() {
    app->dark = SystemUsesDarkTheme();
    auto& t = app->theme;
    if (app->dark)
        t = {Hex(0x14171D), Hex(0x1C2028), Hex(0x272C37), Hex(0x2E3440), Hex(0xE9EDF3), Hex(0xA0A9B8),
             Hex(0x6B7586), Hex(0x5B8CFF), Hex(0x7AA2FF), Hex(0xFFFFFF), Hex(0x5B8CFF, 0.18f), Hex(0x3CC486),
             Hex(0xFF6B63), Hex(0x0E1014), Hex(0x000000, 0.5f), Hex(0x5B8CFF)};
    else
        t = {Hex(0xF4F6FA), Hex(0xFFFFFF), Hex(0xEEF2F8), Hex(0xDCE3EE), Hex(0x1D2737), Hex(0x5F6B7E),
             Hex(0x98A3B5), Hex(0x2D68DC), Hex(0x2558BE), Hex(0xFFFFFF), Hex(0x2D68DC, 0.12f), Hex(0x1A8F5A),
             Hex(0xD2423C), Hex(0xE4E8EF), Hex(0x1D2737, 0.18f), Hex(0x2D68DC)};
    EnableDarkMenus(app->dark);
}

ComPtr<ID2D1PathGeometry> BuildPath(const std::vector<PathCmd>& path, float scale, D2D1_POINT_2F o, bool filled) {
    ComPtr<ID2D1PathGeometry> geo;
    ComPtr<ID2D1GeometrySink> sink;
    if (FAILED(app->d2d->CreatePathGeometry(&geo)) || FAILED(geo->Open(&sink)))
        return nullptr;
    sink->SetFillMode(D2D1_FILL_MODE_WINDING);
    bool open = false;
    auto P = [&](float x, float y) { return D2D1::Point2F(o.x + x * scale, o.y + y * scale); };
    for (const auto& c : path) {
        switch (c.op) {
        case 'M':
            if (open)
                sink->EndFigure(D2D1_FIGURE_END_OPEN);
            sink->BeginFigure(P(c.v[0], c.v[1]), filled ? D2D1_FIGURE_BEGIN_FILLED : D2D1_FIGURE_BEGIN_HOLLOW);
            open = true;
            break;
        case 'L':
            if (open)
                sink->AddLine(P(c.v[0], c.v[1]));
            break;
        case 'C':
            if (open)
                sink->AddBezier(D2D1::BezierSegment(P(c.v[0], c.v[1]), P(c.v[2], c.v[3]), P(c.v[4], c.v[5])));
            break;
        case 'Z':
            if (open)
                sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            open = false;
            break;
        }
    }
    if (open)
        sink->EndFigure(D2D1_FIGURE_END_OPEN);
    sink->Close();
    return geo;
}

void DrawItems(const std::vector<DrawItem>& items, float scale, D2D1_POINT_2F offset) {
    for (const auto& it : items) {
        auto geo = BuildPath(it.path, scale, offset, it.fill);
        if (!geo)
            continue;
        if (it.fill) {
            auto* b = Brush(Rgb(it.fillColor));
            b->SetOpacity(it.opacity);
            app->target->FillGeometry(geo.Get(), b);
        }
        if (it.stroke) {
            auto* b = Brush(Rgb(it.strokeColor));
            b->SetOpacity(it.opacity);
            app->target->DrawGeometry(geo.Get(), b, std::max(0.6f, it.width * scale),
                                      it.round ? app->roundStroke.Get() : app->flatStroke.Get());
        }
        app->brush->SetOpacity(1.f);
    }
}

ID2D1Bitmap* ImageBitmap(const std::shared_ptr<ImageData>& img) {
    if (!img || !app->target)
        return nullptr;
    auto it = app->images.find(img.get());
    if (it != app->images.end())
        return it->second.Get();
    std::vector<uint8_t> pm(img->bgra);
    for (size_t i = 0; i + 3 < pm.size(); i += 4) {
        unsigned a = pm[i + 3];
        pm[i] = uint8_t(pm[i] * a / 255);
        pm[i + 1] = uint8_t(pm[i + 1] * a / 255);
        pm[i + 2] = uint8_t(pm[i + 2] * a / 255);
    }
    ComPtr<ID2D1Bitmap> bmp;
    app->target->CreateBitmap(D2D1::SizeU(UINT32(img->w), UINT32(img->h)), pm.data(), UINT32(img->w * 4),
                              D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,
                                                                       D2D1_ALPHA_MODE_PREMULTIPLIED)),
                              &bmp);
    app->images[img.get()] = bmp;
    return bmp.Get();
}

namespace {
constexpr wchar_t kPen = 0xE76D, kHighlight = 0xE7E6, kEraser = 0xE75C, kPicture = 0xE8B9, kCalendar = 0xE787;

void Squiggle(D2D1_RECT_F r, D2D1_COLOR_F c, float amp, float turns) {
    std::vector<PathCmd> p;
    float w = r.right - r.left, h = r.bottom - r.top;
    for (int i = 0; i <= 24; ++i) {
        float u = i / 24.f;
        float x = r.left + u * w, y = r.top + h * 0.45f + std::sin(u * turns) * h * amp * (1.1f - u * 0.6f);
        p.push_back({char(i ? 'L' : 'M'), {x, y}});
    }
    auto geo = BuildPath(p, 1.f, {0, 0}, false);
    app->target->DrawGeometry(geo.Get(), Brush(c), 1.6f, app->roundStroke.Get());
    app->target->DrawLine({r.left, r.bottom - 1}, {r.right, r.bottom - 1}, Brush(WithAlpha(c, 0.5f)), 1.f);
}
} // namespace

void DrawToolIcon(Tool t, int markShape, D2D1_RECT_F r, D2D1_COLOR_F c) {
    float cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
    auto box = [&](float s) { return Rect(cx - s, cy - s, cx + s, cy + s); };
    switch (t) {
    case Tool::Select: {
        std::vector<PathCmd> p;
        float x = cx - 4.5f, y = cy - 8;
        const float pts[][2] = {{0, 0}, {0, 14}, {3.6f, 10.6f}, {6.2f, 16}, {8.4f, 15}, {5.9f, 9.8f}, {10.6f, 9.8f}};
        for (int i = 0; i < 7; ++i)
            p.push_back({char(i ? 'L' : 'M'), {x + pts[i][0], y + pts[i][1]}});
        p.push_back({'Z', {}});
        auto geo = BuildPath(p, 1.f, {0, 0}, true);
        app->target->DrawGeometry(geo.Get(), Brush(c), 1.4f, app->roundStroke.Get());
        break;
    }
    case Tool::Text:
        Text(L"T", app->big.Get(), Rect(r.left, r.top - 1, r.right, r.bottom - 1), c, DWRITE_TEXT_ALIGNMENT_CENTER);
        break;
    case Tool::Date:
        Glyph(kCalendar, r, c);
        break;
    case Tool::Mark: {
        Element e;
        e.kind = Kind::Mark;
        e.mark = MarkShape(markShape);
        auto b = box(8);
        e.x = b.left;
        e.y = b.top;
        e.w = e.h = 16;
        auto items = encre::DrawItems(e);
        for (auto& it : items) {
            it.fillColor = it.strokeColor = 0;
        }
        for (auto& it : items) {
            auto geo = BuildPath(it.path, 1.f, {0, 0}, it.fill);
            if (it.fill)
                app->target->FillGeometry(geo.Get(), Brush(c));
            if (it.stroke)
                app->target->DrawGeometry(geo.Get(), Brush(c), std::max(1.6f, it.width),
                                          it.round ? app->roundStroke.Get() : app->flatStroke.Get());
        }
        break;
    }
    case Tool::Signature:
        Squiggle(Rect(cx - 10, cy - 8, cx + 10, cy + 8), c, 0.45f, 11.f);
        break;
    case Tool::Initials: {
        auto f = app->captionBold.Get();
        Text(L"A.B", f, Rect(r.left, r.top - 2, r.right, r.bottom - 6), c, DWRITE_TEXT_ALIGNMENT_CENTER);
        app->target->DrawLine({cx - 9, cy + 7}, {cx + 9, cy + 7}, Brush(WithAlpha(c, 0.5f)), 1.f);
        break;
    }
    case Tool::Pen:
        Glyph(kPen, r, c);
        break;
    case Tool::Highlight:
        Glyph(kHighlight, r, c);
        break;
    case Tool::Whiteout:
        Glyph(kEraser, r, c);
        break;
    case Tool::Rect:
        app->target->DrawRectangle(Rect(cx - 8, cy - 6, cx + 8, cy + 6), Brush(c), 1.6f);
        break;
    case Tool::Ellipse:
        app->target->DrawEllipse(D2D1::Ellipse({cx, cy}, 9, 6.5f), Brush(c), 1.6f);
        break;
    case Tool::Line:
        app->target->DrawLine({cx - 8, cy + 6}, {cx + 8, cy - 6}, Brush(c), 1.8f, app->roundStroke.Get());
        break;
    case Tool::Image:
        Glyph(kPicture, r, c);
        break;
    default:
        break;
    }
}

float Button(float x, float y, float h, std::wstring_view label, Action a, int index, bool primary, wchar_t glyph,
             bool enabled, std::wstring tip, bool active) {
    const auto& t = app->theme;
    float tw = label.empty() ? 0 : TextWidth(app->button.Get(), label);
    float iw = glyph ? (label.empty() ? 16.f : 24.f) : 0.f;
    float w = tw + iw + (label.empty() ? 20 : 28);
    auto r = Rect(x, y, x + w, y + h);
    bool hot = enabled && Hovered(a, index);
    if (primary) {
        Fill(r, 8, !enabled ? WithAlpha(t.accent, 0.35f) : hot ? t.accentHover : t.accent);
    } else {
        Fill(r, 8, active ? t.accentSoft : hot ? t.hover : t.surface);
        Stroke(r, 8, active ? WithAlpha(t.accent, 0.5f) : t.border);
    }
    D2D1_COLOR_F ink = primary ? t.accentInk : !enabled ? t.faint : active ? t.accent : t.ink;
    float cx = x + (label.empty() ? 10 : 14);
    if (glyph) {
        Glyph(glyph, Rect(cx, y, cx + 16, y + h), ink);
        cx += iw;
    }
    if (!label.empty())
        Text(label, app->button.Get(), Rect(cx, y, x + w, y + h), ink);
    if (enabled)
        AddHit(r, a, index, std::move(tip));
    return w;
}

float IconButton(float x, float y, float size, wchar_t glyph, Action a, int index, std::wstring tip, bool active,
                 bool enabled) {
    const auto& t = app->theme;
    auto r = Rect(x, y, x + size, y + size);
    bool hot = enabled && Hovered(a, index);
    if (active)
        Fill(r, 7, t.accentSoft);
    else if (hot)
        Fill(r, 7, t.hover);
    Glyph(glyph, r, !enabled ? t.faint : active ? t.accent : t.ink);
    if (enabled)
        AddHit(r, a, index, std::move(tip));
    return size;
}

void DrawLineInput(const LineInput& in, D2D1_RECT_F r, bool focused, std::wstring_view placeholder,
                   IDWriteTextFormat* f) {
    const auto& t = app->theme;
    f = f ? f : app->body.Get();
    Fill(r, 8, t.surface);
    Stroke(r, 8, focused ? t.accent : t.border, focused ? 1.5f : 1.f);
    std::wstring shown = in.password ? std::wstring(in.text.size(), L'•') : in.text;
    auto inner = Rect(r.left + 12, r.top, r.right - 12, r.bottom);
    if (shown.empty() && !placeholder.empty())
        Text(placeholder, f, inner, t.faint);
    ComPtr<IDWriteTextLayout> layout;
    app->dwrite->CreateTextLayout(shown.c_str(), UINT32(shown.size()), f, 4000.f, r.bottom - r.top, &layout);
    if (!layout)
        return;
    if (focused && in.anchor != in.caret) {
        size_t a = std::min(in.anchor, in.caret), b = std::max(in.anchor, in.caret);
        DWRITE_HIT_TEST_METRICS m[8];
        UINT32 n = 0;
        layout->HitTestTextRange(UINT32(a), UINT32(b - a), inner.left, r.top, m, 8, &n);
        for (UINT32 i = 0; i < n; ++i)
            Fill(Rect(m[i].left, r.top + 7, m[i].left + m[i].width, r.bottom - 7), 0, WithAlpha(t.accent, 0.3f));
    }
    app->target->PushAxisAlignedClip(inner, D2D1_ANTIALIAS_MODE_ALIASED);
    app->target->DrawTextLayout({inner.left, r.top}, layout.Get(), Brush(t.ink));
    app->target->PopAxisAlignedClip();
    if (focused && app->edit.caretOn) {
        float cx, cy;
        DWRITE_HIT_TEST_METRICS m{};
        layout->HitTestTextPosition(UINT32(in.caret), FALSE, &cx, &cy, &m);
        float x = inner.left + cx;
        app->target->DrawLine({x, r.top + 8}, {x, r.bottom - 8}, Brush(t.ink), 1.2f);
    }
}

} // namespace encre::ui
