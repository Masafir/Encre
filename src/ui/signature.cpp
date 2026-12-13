// Boîte « Signature » / « Paraphe » : dessiner, écrire ou importer, puis poser sur la page.
#include <windows.h>

#include <shobjidl.h>

#include <algorithm>
#include <cmath>

#include "core/text.h"
#include "ui/app.h"

namespace encre::ui {
namespace {

constexpr wchar_t kClose = 0xE711, kOpen = 0xE8E5, kCheck = 0xE73E;
const uint32_t kInkColors[] = {0x000000, 0x1A3A8F, 0x2D68DC};
const float kInkWidths[] = {1.6f, 2.6f, 4.0f};

D2D1_RECT_F g_card, g_content;
struct SavedThumb {
    int index;
    D2D1_RECT_F rect;
};

std::vector<int> SavedForRole() {
    std::vector<int> out;
    std::string role = app->sig.initials ? "initials" : "signature";
    for (int i = 0; i < int(app->signatures.size()); ++i)
        if (app->signatures[size_t(i)].role == role)
            out.push_back(i);
    return out;
}

// Dessine un élément (signature) ajusté dans un rectangle.
void DrawPreview(const Element& src, D2D1_RECT_F r) {
    Element e = src;
    float ew = std::max(1.f, e.w), eh = std::max(1.f, e.h);
    float s = std::min((r.right - r.left) / ew, (r.bottom - r.top) / eh);
    D2D1_POINT_2F o{(r.left + r.right - ew * s) / 2, (r.top + r.bottom - eh * s) / 2};
    e.x = 0;
    e.y = 0;
    switch (e.kind) {
    case Kind::Text: {
        auto layout = text::Layout(e);
        if (!layout)
            break;
        app->target->SetTransform(D2D1::Matrix3x2F::Scale(s, s) * D2D1::Matrix3x2F::Translation(o.x, o.y));
        app->target->DrawTextLayout({0, 0}, layout.Get(), Brush(Rgb(e.color)), D2D1_DRAW_TEXT_OPTIONS_NO_SNAP);
        app->target->SetTransform(D2D1::Matrix3x2F::Identity());
        break;
    }
    case Kind::Image:
        if (auto* bmp = ImageBitmap(e.image))
            app->target->DrawBitmap(bmp, Rect(o.x, o.y, o.x + ew * s, o.y + eh * s), 1.f,
                                    D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
        break;
    default:
        DrawItems(encre::DrawItems(e), s, o);
    }
}

std::vector<std::wstring> ScriptFonts() {
    static const wchar_t* candidates[] = {L"Segoe Script",     L"Ink Free",        L"Lucida Handwriting",
                                          L"Brush Script MT",  L"Freestyle Script", L"Mistral",
                                          L"Vladimir Script",  L"Edwardian Script ITC", L"Monotype Corsiva",
                                          L"Segoe Print",      L"Bradley Hand ITC", L"Gabriola"};
    std::vector<std::wstring> out;
    for (const wchar_t* c : candidates)
        if (out.size() < 6 && text::HasFamily(c))
            out.push_back(c);
    if (out.empty())
        out.push_back(L"Times New Roman");
    return out;
}

std::shared_ptr<ImageData> WithoutBackground(const std::shared_ptr<ImageData>& src) {
    auto img = std::make_shared<ImageData>(*src);
    for (size_t i = 0; i + 3 < img->bgra.size(); i += 4) {
        int l = (img->bgra[i] * 29 + img->bgra[i + 1] * 150 + img->bgra[i + 2] * 77) >> 8;
        int a = l >= 228 ? 0 : l <= 170 ? 255 : (228 - l) * 255 / 58;
        img->bgra[i + 3] = uint8_t(std::min<int>(img->bgra[i + 3], a));
    }
    img->alpha = true;
    img->jpeg = false;
    img->encoded = EncodePng(img->w, img->h, img->bgra);
    return img;
}

bool HasContent() {
    const auto& s = app->sig;
    switch (s.tab) {
    case 0: return !s.strokes.empty();
    case 1: return !s.name.text.empty();
    default: return s.image != nullptr;
    }
}

Element Build() {
    auto& s = app->sig;
    Element e;
    e.role = s.initials ? "initials" : "signature";
    float targetH = s.initials ? 22.f : 42.f;
    if (s.tab == 0) {
        float l = 1e9f, t = 1e9f, r = -1e9f, b = -1e9f;
        for (const auto& st : s.strokes)
            for (const auto& p : st) {
                l = std::min(l, p.x);
                t = std::min(t, p.y);
                r = std::max(r, p.x);
                b = std::max(b, p.y);
            }
        float pen = kInkWidths[s.width];
        l -= pen;
        t -= pen;
        r += pen;
        b += pen;
        float w = std::max(4.f, r - l), h = std::max(4.f, b - t);
        e.kind = Kind::Ink;
        e.color = s.color;
        e.inkWidth = pen / h;
        for (const auto& st : s.strokes) {
            std::vector<Pt> pts;
            for (const auto& p : st)
                pts.push_back({(p.x - l) / w, (p.y - t) / h});
            e.strokes.push_back(std::move(pts));
        }
        // La hauteur suit la taille réelle du tracé : un petit gribouillis reste petit.
        float padH = s.pad.bottom - s.pad.top;
        e.h = std::clamp(targetH * 1.6f * h / padH, targetH * 0.6f, targetH * 1.6f);
        e.w = e.h * w / h;
    } else if (s.tab == 1) {
        e.kind = Kind::Text;
        e.text = s.name.text;
        e.font = s.fonts.empty() ? L"Segoe Script" : s.fonts[size_t(s.font)];
        e.size = s.initials ? 16.f : 26.f;
        e.color = s.color;
        text::Measure(e);
    } else {
        e.kind = Kind::Image;
        e.image = s.removeBg ? WithoutBackground(s.image) : s.image;
        e.h = targetH;
        e.w = targetH * float(e.image->w) / float(std::max(1, e.image->h));
    }
    return e;
}

void Remember(const Element& e) {
    SavedSignature saved{e.role, e};
    saved.element.page = 0;
    saved.element.x = saved.element.y = 0;
    app->signatures.insert(app->signatures.begin(), saved);
    int count = 0;
    for (auto it = app->signatures.begin(); it != app->signatures.end();) {
        if (it->role == e.role && ++count > 6)
            it = app->signatures.erase(it);
        else
            ++it;
    }
    SaveSignatures(app->signatures);
}

void Import() {
    ComPtr<IFileOpenDialog> dlg;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg))))
        return;
    COMDLG_FILTERSPEC types[] = {{L"Images", L"*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.tif;*.tiff;*.webp"}};
    dlg->SetFileTypes(1, types);
    dlg->SetTitle(L"Image de la signature");
    if (FAILED(dlg->Show(app->hwnd)))
        return;
    ComPtr<IShellItem> item;
    PWSTR path = nullptr;
    if (FAILED(dlg->GetResult(&item)) || FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)))
        return;
    std::string bytes;
    bool ok = ReadFileBytes(path, bytes);
    CoTaskMemFree(path);
    auto img = ok ? DecodeImage(std::move(bytes)) : nullptr;
    if (!img) {
        ShowToast(L"Cette image ne peut pas être lue.", 2);
        return;
    }
    app->sig.image = img;
    app->sig.removeBg = !img->alpha;
    Invalidate();
}

} // namespace

void OpenSignature(bool initials) {
    EndEdit();
    app->placing.reset();
    auto& s = app->sig;
    bool keepName = !s.name.text.empty();
    std::wstring name = s.name.text;
    s = SigDialog();
    s.initials = initials;
    s.color = app->settings.inkColor;
    s.fonts = ScriptFonts();
    if (keepName) {
        s.name.text = name;
        s.name.caret = s.name.anchor = name.size();
    }
    app->overlay = Overlay::Signature;
    Invalidate();
}

void StartPlacing(Element e) {
    if (app->replaceId) {
        // « Changer » : la nouvelle signature prend la place de l'ancienne, centrée au même endroit.
        uint32_t old = app->replaceId;
        app->replaceId = 0;
        if (const Element* prev = app->doc.Find(old)) {
            Box b = Bounds(*prev);
            e.page = prev->page;
            e.x = (b.l + b.r) / 2 - e.w / 2;
            e.y = (b.t + b.b) / 2 - e.h / 2;
            app->doc.Checkpoint();
            app->doc.Remove(old);
            app->selection = {app->doc.Add(std::move(e)).id};
            app->overlay = Overlay::None;
            MarkChanged();
            return;
        }
    }
    app->placing = std::make_unique<Element>(std::move(e));
    app->overlay = Overlay::None;
    SetCursor(LoadCursorW(nullptr, IDC_CROSS));
    ShowToast(L"Cliquez sur la page pour poser. Échap pour annuler.", 0, {}, 0, 6);
    Invalidate();
}

void PaintSignature() {
    const auto& t = app->theme;
    auto& s = app->sig;
    auto size = app->target->GetSize();
    Fill(Rect(0, 0, size.width, size.height), 0, Hex(0x000000, 0.38f));
    AddHit(Rect(0, 0, size.width, size.height), Action::Backdrop);
    auto saved = SavedForRole();
    float w = 700, h = 500.f + (saved.empty() ? 0.f : 92.f);
    float x = (size.width - w) / 2, y = std::max(8.f, (size.height - h) / 2);
    g_card = Rect(x, y, x + w, y + h);
    Fill(Rect(x, y + 4, x + w, y + h + 6), 16, t.shadow);
    Fill(g_card, 16, t.surface);
    Stroke(g_card, 16, t.border);
    AddHit(g_card, Action::None);
    Text(s.initials ? L"Paraphe" : L"Signature", app->big.Get(), Rect(x + 28, y + 18, x + w - 70, y + 54), t.ink);
    IconButton(x + w - 52, y + 18, 34, kClose, Action::SigCancel, -1, L"Fermer (Échap)");
    float cy = y + 66;

    if (!saved.empty()) {
        Text(s.initials ? L"MES PARAPHES" : L"MES SIGNATURES", app->captionBold.Get(), Rect(x + 28, cy, x + w, cy + 18),
             t.faint);
        cy += 22;
        float tx = x + 28;
        for (int i = 0; i < int(saved.size()) && tx + 100 < x + w - 20; ++i) {
            auto r = Rect(tx, cy, tx + 100, cy + 56);
            bool hot = Contains(r, app->mouse);
            Fill(r, 8, Hex(0xFFFFFF));
            Stroke(r, 8, hot ? t.accent : t.border, hot ? 1.5f : 1.f);
            DrawPreview(app->signatures[size_t(saved[size_t(i)])].element, Deflate(r, 8));
            AddHit(r, Action::SigSaved, saved[size_t(i)], L"Poser cette signature");
            if (hot) {
                auto del = Rect(r.right - 22, r.top + 2, r.right - 2, r.top + 22);
                Fill(del, 10, t.surface);
                Glyph(kClose, del, t.danger, app->iconSmall.Get());
                AddHit(del, Action::SigSavedDelete, saved[size_t(i)], L"Oublier");
            }
            tx += 108;
        }
        cy += 70;
    }

    // Onglets
    const wchar_t* tabs[] = {L"Dessiner", L"Écrire", L"Importer"};
    float tx = x + 28;
    auto seg = Rect(tx, cy, tx + 3 * 112 + 8, cy + 38);
    Fill(seg, 10, t.bg);
    for (int i = 0; i < 3; ++i) {
        auto r = Rect(tx + 4 + i * 112, cy + 4, tx + 4 + (i + 1) * 112, cy + 34);
        if (s.tab == i)
            Fill(r, 8, t.surface);
        else if (Hovered(Action::SigTab, i))
            Fill(r, 8, t.hover);
        Text(tabs[i], s.tab == i ? app->bodyBold.Get() : app->body.Get(), r, s.tab == i ? t.ink : t.muted,
             DWRITE_TEXT_ALIGNMENT_CENTER);
        AddHit(r, Action::SigTab, i);
    }
    // Couleur de l'encre (dessin et écriture)
    if (s.tab != 2) {
        float cx = x + w - 28 - 3 * 32;
        for (int i = 0; i < 3; ++i) {
            auto r = Rect(cx + i * 32, cy + 5, cx + i * 32 + 28, cy + 33);
            bool on = s.color == kInkColors[i];
            app->target->FillEllipse(D2D1::Ellipse({(r.left + r.right) / 2, (r.top + r.bottom) / 2}, 10, 10),
                                     Brush(Rgb(kInkColors[i])));
            if (on)
                app->target->DrawEllipse(D2D1::Ellipse({(r.left + r.right) / 2, (r.top + r.bottom) / 2}, 13, 13),
                                         Brush(t.accent), 2.f);
            AddHit(r, Action::SigColor, i, i == 0 ? L"Noir" : i == 1 ? L"Bleu encre" : L"Bleu vif");
        }
    }
    cy += 52;
    g_content = Rect(x + 28, cy, x + w - 28, cy + 230);

    if (s.tab == 0) {
        s.pad = g_content;
        Fill(s.pad, 10, Hex(0xFFFFFF));
        Stroke(s.pad, 10, t.border);
        float base = s.pad.bottom - 56;
        app->target->DrawLine({s.pad.left + 30, base}, {s.pad.right - 30, base}, Brush(Hex(0xC9D1DD)), 1.f,
                              app->dashed.Get());
        if (s.strokes.empty())
            Text(L"Signez ici avec la souris, le pavé tactile ou un stylet", app->body.Get(),
                 Rect(s.pad.left, base + 6, s.pad.right, base + 40), Hex(0x98A3B5), DWRITE_TEXT_ALIGNMENT_CENTER);
        std::vector<PathCmd> path;
        for (const auto& st : s.strokes) {
            Element tmp;
            tmp.kind = Kind::Ink;
            tmp.x = 0;
            tmp.y = 0;
            tmp.w = 1;
            tmp.h = 1;
            tmp.strokes = {st};
            auto items = encre::DrawItems(tmp);
            for (auto& it : items)
                path.insert(path.end(), it.path.begin(), it.path.end());
        }
        auto geo = BuildPath(path, 1.f, {0, 0}, false);
        if (geo)
            app->target->DrawGeometry(geo.Get(), Brush(Rgb(s.color)), kInkWidths[s.width], app->roundStroke.Get());
        AddHit(s.pad, Action::None);
        // Épaisseur et effacer
        float by = s.pad.bottom + 12;
        const wchar_t* widths[] = {L"Fin", L"Moyen", L"Épais"};
        float bx = s.pad.left;
        for (int i = 0; i < 3; ++i)
            bx += Button(bx, by, 32, widths[i], Action::SigWidth, i, false, 0, true, {}, s.width == i) + 6;
        float ew = TextWidth(app->button.Get(), L"Effacer") + 28;
        Button(s.pad.right - ew, by, 32, L"Effacer", Action::SigClear, -1, false, 0, !s.strokes.empty());
    } else if (s.tab == 1) {
        auto in = Rect(g_content.left, g_content.top, g_content.right, g_content.top + 40);
        DrawLineInput(s.name, in, true, s.initials ? L"Vos initiales, par exemple : A. L." : L"Prénom Nom");
        AddHit(in, Action::SigInput);
        float gy = in.bottom + 12;
        float cw = (g_content.right - g_content.left - 12) / 2;
        std::wstring sample = s.name.text.empty() ? (s.initials ? L"A. L." : L"Prénom Nom") : s.name.text;
        for (int i = 0; i < int(s.fonts.size()); ++i) {
            float fx = g_content.left + (i % 2) * (cw + 12);
            float fy = gy + (i / 2) * 60;
            auto r = Rect(fx, fy, fx + cw, fy + 54);
            bool on = s.font == i;
            Fill(r, 10, Hex(0xFFFFFF));
            Stroke(r, 10, on ? t.accent : Hovered(Action::SigFont, i) ? t.muted : t.border, on ? 2.f : 1.f);
            auto f = MakeFormat(s.fonts[size_t(i)].c_str(), 24.f, DWRITE_FONT_WEIGHT_NORMAL);
            Text(sample, f.Get(), Rect(r.left + 14, r.top, r.right - 10, r.bottom), Rgb(s.color));
            AddHit(r, Action::SigFont, i, s.fonts[size_t(i)]);
        }
    } else {
        Fill(g_content, 10, t.bg);
        Stroke(g_content, 10, t.border, 1.f, app->dashed.Get());
        if (!s.image) {
            float bw = TextWidth(app->button.Get(), L"Choisir une image…") + 52;
            Button((g_content.left + g_content.right - bw) / 2, g_content.top + 80, 38, L"Choisir une image…",
                   Action::SigImport, -1, true, kOpen);
            Text(L"Une photo ou un scan de votre signature, ou un tampon d'entreprise (PNG, JPG…)", app->caption.Get(),
                 Rect(g_content.left, g_content.top + 130, g_content.right, g_content.top + 154), t.muted,
                 DWRITE_TEXT_ALIGNMENT_CENTER);
        } else {
            auto preview = Rect(g_content.left + 20, g_content.top + 16, g_content.right - 20, g_content.bottom - 60);
            // Damier : montre la transparence
            app->target->PushAxisAlignedClip(preview, D2D1_ANTIALIAS_MODE_ALIASED);
            for (float yy = preview.top; yy < preview.bottom; yy += 10)
                for (float xx = preview.left; xx < preview.right; xx += 10)
                    Fill(Rect(xx, yy, xx + 10, yy + 10), 0,
                         (int((xx - preview.left) / 10) + int((yy - preview.top) / 10)) % 2 ? Hex(0xFFFFFF)
                                                                                             : Hex(0xE9EDF3));
            app->target->PopAxisAlignedClip();
            static std::shared_ptr<ImageData> cachedSrc, cachedOut;
            std::shared_ptr<ImageData> shown = s.image;
            if (s.removeBg) {
                if (cachedSrc != s.image) {
                    cachedSrc = s.image;
                    cachedOut = WithoutBackground(s.image);
                }
                shown = cachedOut;
            }
            Element tmp;
            tmp.kind = Kind::Image;
            tmp.image = shown;
            tmp.w = float(shown->w);
            tmp.h = float(shown->h);
            DrawPreview(tmp, Deflate(preview, 6));
            float by = g_content.bottom - 46;
            Button(g_content.left + 20, by, 32, L"Supprimer le fond blanc", Action::SigRemoveBg, -1, false,
                   s.removeBg ? kCheck : 0, true, {}, s.removeBg);
            float cw2 = TextWidth(app->button.Get(), L"Changer d'image") + 28;
            Button(g_content.right - 20 - cw2, by, 32, L"Changer d'image", Action::SigImport, -1, false);
        }
    }

    // Pied
    float fy = g_card.bottom - 60;
    auto box = Rect(x + 28, fy + 9, x + 46, fy + 27);
    Fill(box, 4, s.remember ? t.accent : t.surface);
    Stroke(box, 4, s.remember ? t.accent : t.muted);
    if (s.remember)
        Glyph(kCheck, box, t.accentInk, app->iconSmall.Get());
    Text(L"Mémoriser pour la prochaine fois", app->body.Get(), Rect(x + 54, fy, x + 330, fy + 36), t.ink);
    AddHit(Rect(x + 24, fy, x + 320, fy + 36), Action::SigRemember);
    float pw = TextWidth(app->button.Get(), L"Placer sur la page") + 28;
    Button(x + w - 28 - pw, fy, 38, L"Placer sur la page", Action::SigPlace, -1, true, 0, HasContent(),
           L"Entrée");
    float cw = TextWidth(app->button.Get(), L"Annuler") + 28;
    Button(x + w - 36 - pw - cw, fy, 38, L"Annuler", Action::SigCancel, -1, false);
}

void SignatureAction(Action a, int index) {
    auto& s = app->sig;
    switch (a) {
    case Action::SigTab:
        s.tab = index;
        break;
    case Action::SigClear:
        s.strokes.clear();
        break;
    case Action::SigColor:
        s.color = kInkColors[index];
        app->settings.inkColor = s.color;
        break;
    case Action::SigWidth:
        s.width = index;
        break;
    case Action::SigFont:
        s.font = index;
        break;
    case Action::SigImport:
        Import();
        break;
    case Action::SigRemoveBg:
        s.removeBg = !s.removeBg;
        break;
    case Action::SigRemember:
        s.remember = !s.remember;
        break;
    case Action::SigCancel:
    case Action::Backdrop:
        app->overlay = Overlay::None;
        app->replaceId = 0;
        if (app->tool == Tool::Signature || app->tool == Tool::Initials)
            app->tool = Tool::Select;
        break;
    case Action::SigPlace: {
        if (!HasContent())
            break;
        Element e = Build();
        if (s.remember)
            Remember(e);
        StartPlacing(e);
        break;
    }
    case Action::SigSaved:
        if (index >= 0 && index < int(app->signatures.size())) {
            // La plus utilisée remonte en tête.
            SavedSignature chosen = app->signatures[size_t(index)];
            app->signatures.erase(app->signatures.begin() + index);
            app->signatures.insert(app->signatures.begin(), chosen);
            SaveSignatures(app->signatures);
            StartPlacing(chosen.element);
        }
        break;
    case Action::SigSavedDelete:
        if (index >= 0 && index < int(app->signatures.size())) {
            app->signatures.erase(app->signatures.begin() + index);
            SaveSignatures(app->signatures);
        }
        break;
    default:
        break;
    }
    Invalidate();
}

bool SignatureKey(WPARAM key) {
    auto& s = app->sig;
    if (key == VK_ESCAPE) {
        SignatureAction(Action::SigCancel, 0);
        return true;
    }
    if (key == VK_RETURN) {
        if (HasContent()) {
            SignatureAction(Action::SigPlace, 0);
        } else {
            auto saved = SavedForRole();
            if (!saved.empty())
                SignatureAction(Action::SigSaved, saved[0]);
        }
        return true;
    }
    if (s.tab == 1) {
        if (key == VK_UP || key == VK_DOWN) {
            int n = int(s.fonts.size());
            s.font = (s.font + (key == VK_DOWN ? 2 : n - 2)) % std::max(1, n);
            Invalidate();
            return true;
        }
        return LineKey(s.name, key) || true;
    }
    if (key == VK_DELETE || key == VK_BACK) {
        if (s.tab == 0 && !s.strokes.empty()) {
            if (GetKeyState(VK_CONTROL) < 0 || key == VK_DELETE)
                s.strokes.clear();
            else
                s.strokes.pop_back();
            Invalidate();
        }
        return true;
    }
    if (key == 'Z' && GetKeyState(VK_CONTROL) < 0 && !s.strokes.empty()) {
        s.strokes.pop_back();
        Invalidate();
        return true;
    }
    return true;
}

void SignatureChar(wchar_t ch) {
    auto& s = app->sig;
    if (s.tab != 1 && ch >= 32) {
        // Taper un caractère bascule sur « Écrire » : c'est ce que l'on veut presque toujours.
        if (s.tab == 0 && s.strokes.empty()) {
            s.tab = 1;
        } else {
            return;
        }
    }
    if (s.tab == 1)
        LineChar(s.name, ch);
}

void SignatureMouse(UINT msg, D2D1_POINT_2F p) {
    auto& s = app->sig;
    if (s.tab != 0)
        return;
    if (msg == WM_LBUTTONDOWN && Contains(s.pad, p)) {
        s.strokes.push_back({{p.x, p.y}});
        app->drag = Drag::SigPad;
        SetCapture(app->hwnd);
        Invalidate();
    } else if (msg == WM_MOUSEMOVE && app->drag == Drag::SigPad && !s.strokes.empty()) {
        p.x = std::clamp(p.x, s.pad.left + 2, s.pad.right - 2);
        p.y = std::clamp(p.y, s.pad.top + 2, s.pad.bottom - 2);
        auto& st = s.strokes.back();
        float dx = p.x - st.back().x, dy = p.y - st.back().y;
        if (dx * dx + dy * dy >= 1.2f) {
            st.push_back({p.x, p.y});
            Invalidate();
        }
    } else if (msg == WM_LBUTTONUP && app->drag == Drag::SigPad) {
        app->drag = Drag::None;
        ReleaseCapture();
        Invalidate();
    }
}

} // namespace encre::ui
