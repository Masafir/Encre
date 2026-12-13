// Zone de travail : pages rendues, éléments posés, sélection, poignées et détection des cases.
#include <algorithm>
#include <cmath>
#include <deque>

#include "core/text.h"
#include "ui/app.h"

namespace encre::ui {

void LayoutPages() {
    float y = kCanvasPad, maxW = 0;
    for (auto& p : app->pages) {
        p.top = y;
        y += p.size.h * Scale() + kPageGap;
        maxW = std::max(maxW, p.size.w * Scale());
    }
    app->contentH = app->pages.empty() ? 0 : y - kPageGap + kCanvasPad + 40; // place pour la barre de zoom
    app->contentW = maxW + 2 * kCanvasPad;
}

void ClampScroll() {
    float cw = app->canvas.right - app->canvas.left, ch = app->canvas.bottom - app->canvas.top;
    app->scrollY = std::clamp(app->scrollY, 0.f, std::max(0.f, app->contentH - ch));
    app->scrollX = std::clamp(app->scrollX, 0.f, std::max(0.f, app->contentW - cw));
}

D2D1_RECT_F PageRect(int i) {
    const auto& p = app->pages[size_t(i)];
    float w = p.size.w * Scale(), h = p.size.h * Scale();
    float cw = app->canvas.right - app->canvas.left;
    float x = app->contentW <= cw ? app->canvas.left + (cw - w) / 2 : app->canvas.left + kCanvasPad - app->scrollX +
                                                                          (app->contentW - 2 * kCanvasPad - w) / 2;
    float y = app->canvas.top + p.top - app->scrollY;
    return Rect(x, y, x + w, y + h);
}

int PageAt(D2D1_POINT_2F pt, bool nearest) {
    int best = -1;
    float bestD = 1e9f;
    for (int i = 0; i < int(app->pages.size()); ++i) {
        auto r = PageRect(i);
        if (Contains(r, pt))
            return i;
        if (nearest) {
            float d = pt.y < r.top ? r.top - pt.y : pt.y > r.bottom ? pt.y - r.bottom : 0;
            if (d < bestD) {
                bestD = d;
                best = i;
            }
        }
    }
    return best;
}

Pt ToPage(int page, D2D1_POINT_2F p) {
    auto r = PageRect(page);
    return {(p.x - r.left) / Scale(), (p.y - r.top) / Scale()};
}

D2D1_POINT_2F ToScreen(int page, Pt p) {
    auto r = PageRect(page);
    return {r.left + p.x * Scale(), r.top + p.y * Scale()};
}

D2D1_RECT_F ElementRect(const Element& e) {
    Box b = Bounds(e);
    auto a = ToScreen(e.page, {b.l, b.t});
    auto c = ToScreen(e.page, {b.r, b.b});
    return Rect(a.x, a.y, c.x, c.y);
}

IDWriteTextLayout* LayoutFor(const Element& e) {
    std::wstring key = e.text + L"\x1f" + e.font + L"\x1f" + std::to_wstring(e.size) + L"\x1f" +
                       std::to_wstring(int(e.bold) | int(e.italic) << 1 | int(e.underline) << 2 | int(e.strike) << 3 |
                                       int(e.autoWidth) << 4) +
                       L"\x1f" + std::to_wstring(e.align) + L"\x1f" + std::to_wstring(e.spacing) + L"\x1f" +
                       std::to_wstring(e.leading) + L"\x1f" + (e.autoWidth ? L"" : std::to_wstring(e.w));
    auto& slot = app->layouts[e.id];
    if (!slot.second || slot.first != key) {
        slot.first = key;
        slot.second = text::Layout(e);
    }
    return slot.second.Get();
}

// ---------------------------------------------------------------------------------------------
// Rendu des pages

void RequestRenders() {
    if (!app->hasDoc)
        return;
    int n = int(app->pages.size());
    int first = n, last = -1;
    for (int i = 0; i < n; ++i) {
        auto r = PageRect(i);
        if (r.bottom >= app->canvas.top - 200 && r.top <= app->canvas.bottom + 200) {
            first = std::min(first, i);
            last = std::max(last, i);
        }
    }
    if (last < 0)
        return;
    // Les plus proches d'abord : la file de rendu traite la dernière demande en premier.
    std::vector<int> order;
    for (int i = std::max(0, first - 1); i <= std::min(n - 1, last + 1); ++i)
        order.push_back(i);
    int center = CurrentPage();
    std::sort(order.begin(), order.end(), [&](int a, int b) { return std::abs(a - center) > std::abs(b - center); });
    for (int i : order) {
        auto& p = app->pages[size_t(i)];
        int desired = int(std::min(4096.f, Px(p.size.w * Scale())));
        desired = std::max(desired, 64);
        bool stale = std::abs(p.bitmapW - desired) > desired * 0.12f;
        if (stale && p.requestedW != desired) {
            p.requestedW = desired;
            app->view.Request(i, desired);
        }
    }
    // Libère la mémoire des pages éloignées.
    for (int i = 0; i < n; ++i) {
        if (i >= first - 6 && i <= last + 6)
            continue;
        auto& p = app->pages[size_t(i)];
        if (p.bitmap || !p.pixels.empty()) {
            p.bitmap.Reset();
            p.pixels.clear();
            p.pixels.shrink_to_fit();
            p.bitmapW = p.requestedW = 0;
        }
    }
}

void OnPageReady() {
    RenderResult r;
    bool any = false;
    while (app->view.Take(r)) {
        if (r.page < 0 || r.page >= int(app->pages.size()) || !app->target)
            continue;
        auto& p = app->pages[size_t(r.page)];
        ComPtr<ID2D1Bitmap> bmp;
        if (FAILED(app->target->CreateBitmap(
                D2D1::SizeU(UINT32(r.w), UINT32(r.h)), r.bgra.data(), UINT32(r.w * 4),
                D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)),
                &bmp)))
            continue;
        p.bitmap = bmp;
        p.bitmapW = r.w;
        p.pixels = std::move(r.bgra);
        p.pxW = r.w;
        p.pxH = r.h;
        any = true;
    }
    if (any)
        Invalidate();
}

// ---------------------------------------------------------------------------------------------
// Dessin

namespace {

void DrawElement(const Element& e, float opacityMul = 1.f) {
    auto origin = ToScreen(e.page, {0, 0});
    float s = Scale();
    const auto& t = app->theme;
    switch (e.kind) {
    case Kind::Text: {
        bool editing = app->edit.id == e.id;
        if (e.hasFill) {
            float pad = e.size * 0.12f;
            auto* b = Brush(Rgb(e.fill));
            b->SetOpacity(e.opacity * opacityMul);
            app->target->FillRectangle(Rect(origin.x + (e.x - pad) * s, origin.y + e.y * s,
                                            origin.x + (e.x + e.w + pad) * s, origin.y + (e.y + e.h) * s),
                                       b);
        }
        if (e.text.empty() && !editing) {
            // Zone vide (souvent un champ préparé) : contour pointillé discret.
            auto r = ElementRect(e);
            Fill(r, 2, WithAlpha(t.accent, 0.07f));
            Stroke(r, 2, WithAlpha(t.accent, 0.55f), 1.f, app->dashed.Get());
            break;
        }
        auto* layout = LayoutFor(e);
        if (!layout)
            break;
        app->target->SetTransform(D2D1::Matrix3x2F::Scale(s, s) * D2D1::Matrix3x2F::Translation(origin.x, origin.y));
        auto* b = Brush(Rgb(e.color));
        b->SetOpacity(e.opacity * opacityMul);
        app->target->DrawTextLayout({e.x, e.y}, layout, b, D2D1_DRAW_TEXT_OPTIONS_NO_SNAP);
        app->target->SetTransform(D2D1::Matrix3x2F::Identity());
        app->brush->SetOpacity(1.f);
        break;
    }
    case Kind::Image:
        if (auto* bmp = ImageBitmap(e.image))
            app->target->DrawBitmap(bmp, ElementRect(e), e.opacity * opacityMul,
                                    D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
        break;
    default: {
        auto items = encre::DrawItems(e);
        for (auto& it : items)
            it.opacity *= opacityMul;
        DrawItems(items, s, origin);
        break;
    }
    }
}

std::vector<D2D1_POINT_2F> Handles(const Element& e) {
    auto r = ElementRect(e);
    if (e.kind == Kind::Line) {
        auto a = ToScreen(e.page, {e.x, e.y});
        auto b = ToScreen(e.page, {e.x + e.w, e.y + e.h});
        return {a, b};
    }
    float cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
    return {{r.left, r.top}, {cx, r.top},    {r.right, r.top}, {r.right, cy},
            {r.right, r.bottom}, {cx, r.bottom}, {r.left, r.bottom}, {r.left, cy}};
}

bool HandleEnabled(const Element& e, int i) {
    if (e.kind == Kind::Line)
        return true;
    if (e.kind == Kind::Text)
        return i == 3 || i == 7 || i == 4; // largeur à gauche/droite, taille du texte au coin
    if (e.KeepsAspect())
        return i % 2 == 0; // coins seulement
    return true;
}

} // namespace

int HitHandle(D2D1_POINT_2F p) {
    if (app->selection.size() != 1 || app->edit.id)
        return -1;
    const Element* e = app->doc.Find(app->selection[0]);
    if (!e)
        return -1;
    auto hs = Handles(*e);
    for (int i = 0; i < int(hs.size()); ++i)
        if (HandleEnabled(*e, i) && std::fabs(p.x - hs[size_t(i)].x) <= 7 && std::fabs(p.y - hs[size_t(i)].y) <= 7)
            return i;
    return -1;
}

uint32_t HitElement(D2D1_POINT_2F p) {
    for (auto it = app->doc.elements.rbegin(); it != app->doc.elements.rend(); ++it) {
        const Element& e = *it;
        if (e.page < 0 || e.page >= int(app->pages.size()))
            continue;
        if (e.kind == Kind::Line) {
            auto a = ToScreen(e.page, {e.x, e.y});
            auto b = ToScreen(e.page, {e.x + e.w, e.y + e.h});
            float dx = b.x - a.x, dy = b.y - a.y, len2 = dx * dx + dy * dy;
            float u = len2 > 0 ? std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / len2, 0.f, 1.f) : 0.f;
            float qx = a.x + u * dx - p.x, qy = a.y + u * dy - p.y;
            if (qx * qx + qy * qy <= 36 + e.lineWidth * Scale() * e.lineWidth * Scale() / 4)
                return e.id;
            continue;
        }
        auto r = ElementRect(e);
        float pad = e.kind == Kind::Text ? 4.f : 3.f;
        if (Contains(Deflate(r, -pad), p))
            return e.id;
    }
    return 0;
}

const FormField* FieldAt(int page, Pt p) {
    for (const auto& f : app->fields)
        if (f.page == page && p.x >= f.x && p.x <= f.x + f.w && p.y >= f.y && p.y <= f.y + f.h)
            return &f;
    return nullptr;
}

void PaintCanvas() {
    const auto& t = app->theme;
    auto c = app->canvas;
    Fill(c, 0, t.canvas);
    if (!app->hasDoc)
        return;
    app->target->PushAxisAlignedClip(c, D2D1_ANTIALIAS_MODE_ALIASED);
    int n = int(app->pages.size());
    for (int i = 0; i < n; ++i) {
        auto r = PageRect(i);
        if (r.bottom < c.top || r.top > c.bottom)
            continue;
        Fill(Rect(r.left - 1, r.top, r.right + 1, r.bottom + 3), 3, t.shadow);
        Fill(r, 0, Hex(0xFFFFFF));
        auto& p = app->pages[size_t(i)];
        if (p.bitmap)
            app->target->DrawBitmap(p.bitmap.Get(), r, 1.f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
        else
            Text(L"Chargement…", app->body.Get(), r, Hex(0x98A3B5), DWRITE_TEXT_ALIGNMENT_CENTER);
        // Champs de formulaire du PDF : surlignage discret, comme dans les lecteurs PDF.
        for (const auto& f : app->fields) {
            if (f.page != i)
                continue;
            auto a = ToScreen(i, {f.x, f.y});
            auto b = ToScreen(i, {f.x + f.w, f.y + f.h});
            Fill(Rect(a.x, a.y, b.x, b.y), 0, Hex(0x2D68DC, 0.06f));
        }
        for (const auto& e : app->doc.elements)
            if (e.page == i)
                DrawElement(e);
    }

    // Survol, sélection, poignées
    if (app->tool != Tool::Pen && app->drag == Drag::None && !app->placing) {
        uint32_t hover = HitElement(app->mouse);
        if (hover && !IsSelected(hover))
            if (const Element* e = app->doc.Find(hover))
                Stroke(Deflate(ElementRect(*e), -3), 3, WithAlpha(t.select, 0.45f), 1.f);
    }
    for (uint32_t id : app->selection) {
        const Element* e = app->doc.Find(id);
        if (!e)
            continue;
        if (e->kind != Kind::Line)
            Stroke(Deflate(ElementRect(*e), -3), 3, t.select, 1.5f);
        if (app->selection.size() == 1 && !app->edit.id) {
            auto hs = Handles(*e);
            for (int i = 0; i < int(hs.size()); ++i) {
                if (!HandleEnabled(*e, i))
                    continue;
                auto h = Rect(hs[size_t(i)].x - 4.5f, hs[size_t(i)].y - 4.5f, hs[size_t(i)].x + 4.5f,
                              hs[size_t(i)].y + 4.5f);
                Fill(h, 2, Hex(0xFFFFFF));
                Stroke(h, 2, t.select, 1.5f);
            }
        }
    }
    PaintEdit();
    if (app->drag == Drag::Create || app->drag == Drag::Ink)
        DrawElement(app->creating);
    if (app->drag == Drag::Rubber) {
        Fill(app->rubber, 0, WithAlpha(t.select, 0.08f));
        Stroke(app->rubber, 0, t.select, 1.f);
    }
    if (app->placing && Contains(c, app->mouse)) {
        int page = PageAt(app->mouse, false);
        if (page >= 0) {
            Element ghost = *app->placing;
            ghost.page = page;
            Pt p = ToPage(page, app->mouse);
            ghost.x = p.x - ghost.w / 2;
            ghost.y = p.y - ghost.h / 2;
            DrawElement(ghost, 0.65f);
            Stroke(Deflate(ElementRect(ghost), -3), 3, WithAlpha(t.select, 0.6f), 1.f, app->dashed.Get());
        }
    }
    if (app->guideX >= 0)
        app->target->DrawLine({app->guideX, c.top}, {app->guideX, c.bottom}, Brush(Hex(0xE5484D)), 1.f);
    if (app->guideY >= 0)
        app->target->DrawLine({c.left, app->guideY}, {c.right, app->guideY}, Brush(Hex(0xE5484D)), 1.f);
    app->target->PopAxisAlignedClip();
}

// ---------------------------------------------------------------------------------------------
// Zoom et défilement

void SetZoom(float zoom, D2D1_POINT_2F anchor) {
    zoom = std::clamp(zoom, 0.25f, 6.f);
    if (!app->hasDoc) {
        app->zoom = zoom;
        return;
    }
    int page = PageAt(anchor, true);
    Pt p = page >= 0 ? ToPage(page, anchor) : Pt{};
    app->zoom = zoom;
    LayoutPages();
    if (page >= 0) {
        auto now = ToScreen(page, p);
        app->scrollX += now.x - anchor.x;
        app->scrollY += now.y - anchor.y;
    }
    ClampScroll();
    RequestRenders();
    Invalidate();
}

void ZoomFit() {
    float maxW = 1;
    for (const auto& p : app->pages)
        maxW = std::max(maxW, p.size.w);
    float cw = app->canvas.right - app->canvas.left - 2 * kCanvasPad;
    float z = cw / (maxW * 96.f / 72.f);
    int page = CurrentPage();
    app->zoom = std::clamp(z, 0.3f, 1.6f);
    LayoutPages();
    ScrollToPage(page);
}

int CurrentPage() {
    if (app->pages.empty())
        return 0;
    float mid = (app->canvas.top + app->canvas.bottom) / 2;
    int best = 0;
    float bestD = 1e9f;
    for (int i = 0; i < int(app->pages.size()); ++i) {
        auto r = PageRect(i);
        float d = mid < r.top ? r.top - mid : mid > r.bottom ? mid - r.bottom : 0;
        if (d < bestD) {
            bestD = d;
            best = i;
        }
    }
    return best;
}

void ScrollToPage(int page) {
    if (page < 0 || page >= int(app->pages.size()))
        return;
    app->scrollY = app->pages[size_t(page)].top - kCanvasPad / 2;
    ClampScroll();
    RequestRenders();
    Invalidate();
}

void ScrollToElement(const Element& e) {
    auto r = ElementRect(e);
    auto c = app->canvas;
    if (r.top < c.top + 20 || r.bottom > c.bottom - 60)
        app->scrollY += (r.top + r.bottom) / 2 - (c.top + c.bottom) / 2;
    if (r.left < c.left + 10 || r.right > c.right - 10)
        app->scrollX += (r.left + r.right) / 2 - (c.left + c.right) / 2;
    ClampScroll();
    RequestRenders();
    Invalidate();
}

// ---------------------------------------------------------------------------------------------
// Détection des cases et des lignes dans le rendu de la page

namespace {
inline int Luma(const std::vector<uint8_t>& px, int w, int x, int y) {
    size_t i = (size_t(y) * size_t(w) + size_t(x)) * 4;
    return (px[i] * 29 + px[i + 1] * 150 + px[i + 2] * 77) >> 8;
}
} // namespace

bool DetectBox(int page, Pt at, Box& out, float maxSize) {
    if (page < 0 || page >= int(app->pages.size()))
        return false;
    const auto& p = app->pages[size_t(page)];
    if (p.pixels.empty() || p.pxW <= 0)
        return false;
    float s = p.pxW / p.size.w; // pixels par point
    int sx = int(at.x * s), sy = int(at.y * s);
    if (sx < 0 || sy < 0 || sx >= p.pxW || sy >= p.pxH)
        return false;
    const int light = 175;
    if (Luma(p.pixels, p.pxW, sx, sy) < light)
        return false;
    int R = int(maxSize * s);
    int x0 = std::max(0, sx - R), x1 = std::min(p.pxW - 1, sx + R);
    int y0 = std::max(0, sy - R), y1 = std::min(p.pxH - 1, sy + R);
    int ww = x1 - x0 + 1, hh = y1 - y0 + 1;
    std::vector<uint8_t> seen(size_t(ww) * hh, 0);
    std::deque<std::pair<int, int>> q;
    q.push_back({sx, sy});
    seen[size_t(sy - y0) * ww + (sx - x0)] = 1;
    int minX = sx, maxX = sx, minY = sy, maxY = sy;
    size_t count = 0;
    while (!q.empty()) {
        auto [x, y] = q.front();
        q.pop_front();
        if (++count > size_t(ww) * hh)
            return false;
        if (x == x0 || x == x1 || y == y0 || y == y1)
            return false; // la zone n'est pas fermée
        minX = std::min(minX, x);
        maxX = std::max(maxX, x);
        minY = std::min(minY, y);
        maxY = std::max(maxY, y);
        const int dx[4] = {1, -1, 0, 0}, dy[4] = {0, 0, 1, -1};
        for (int k = 0; k < 4; ++k) {
            int nx = x + dx[k], ny = y + dy[k];
            size_t idx = size_t(ny - y0) * ww + (nx - x0);
            if (seen[idx])
                continue;
            seen[idx] = 1;
            if (Luma(p.pixels, p.pxW, nx, ny) >= light)
                q.push_back({nx, ny});
        }
    }
    out = {minX / s, minY / s, (maxX + 1) / s, (maxY + 1) / s};
    return true;
}

bool DetectLine(int page, Pt at, float& lineY) {
    if (page < 0 || page >= int(app->pages.size()))
        return false;
    const auto& p = app->pages[size_t(page)];
    if (p.pixels.empty())
        return false;
    float s = p.pxW / p.size.w;
    int half = int(14 * s);
    int x0 = std::max(0, int(at.x * s) - half), x1 = std::min(p.pxW - 1, int(at.x * s) + half);
    if (x1 - x0 < 8)
        return false;
    auto darkness = [&](int y) {
        if (y < 0 || y >= p.pxH)
            return 0.f;
        int dark = 0;
        for (int x = x0; x <= x1; ++x)
            if (Luma(p.pixels, p.pxW, x, y) < 140)
                ++dark;
        return float(dark) / float(x1 - x0 + 1);
    };
    int start = int((at.y - 3) * s), end = int((at.y + 16) * s);
    int gap = std::max(2, int(2.2f * s));
    for (int y = std::max(0, start); y <= std::min(p.pxH - 1, end); ++y) {
        if (darkness(y) < 0.3f)
            continue;
        // Une ligne fine : clair juste au-dessus (le texte, lui, est haut).
        if (darkness(y - gap) > 0.12f)
            continue;
        int bottom = y;
        while (bottom + 1 < p.pxH && darkness(bottom + 1) >= 0.3f && bottom - y < gap)
            ++bottom;
        if (darkness(bottom + gap) > 0.12f)
            continue;
        lineY = y / s;
        return true;
    }
    return false;
}

} // namespace encre::ui
