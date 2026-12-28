// Barre d'outils, barre de propriétés, panneau des éléments, barre de zoom, menus surgissants.
#include <windows.h>

#include <commdlg.h>

#include <algorithm>
#include <cmath>
#include <map>

#include "core/text.h"
#include "ui/app.h"
#include "ui/update.h"

namespace encre::ui {
namespace {

constexpr wchar_t kOpen = 0xE8E5, kSave = 0xE74E, kUndo = 0xE7A7, kRedo = 0xE7A6, kMore = 0xE712, kDownload = 0xE896, kDelete = 0xE74D,
                  kCopy = 0xE8C8, kAdd = 0xE710, kRemove = 0xE738, kLeft = 0xE76B, kRight = 0xE76C, kDown = 0xE70D,
                  kClose = 0xE711, kAlignL = 0xE8E4, kAlignC = 0xE8E3, kAlignR = 0xE8E2, kPanel = 0xE8A0,
                  kDoc = 0xE8A5, kPages = 0xE7C3, kMagnet = 0xE71A, kFit = 0xE9A6, kCheck = 0xE73E, kInfo = 0xE946,
                  kWarn = 0xE7BA, kFront = 0xE746, kList = 0xEA37;

const uint32_t kPalette[] = {0x000000, 0x1A3A8F, 0x2D68DC, 0xD2423C, 0x1A8F5A, 0x4A5568, 0x98A3B5, 0xFFFFFF,
                             0xFFE14D, 0xF28C28, 0x7B3FBF, 0xE05297, 0x9CC3FF, 0xA8E6A1, 0xFFF3B0, 0x8B5A2B};
const float kSizes[] = {6, 7, 8, 9, 10, 11, 12, 14, 16, 18, 20, 24, 28, 32, 36, 48, 72};

struct ToolDef {
    Tool tool;
    int mark;
    const wchar_t* tip;
};
const ToolDef kTools[] = {
    {Tool::Select, -1, L"Sélection et déplacement (V)"},
    {Tool::Count, -1, nullptr},
    {Tool::Text, -1, L"Texte : double-cliquez sur la page et tapez (T)"},
    {Tool::Date, -1, L"Date du jour (D)"},
    {Tool::Count, -1, nullptr},
    {Tool::Mark, int(MarkShape::Cross), L"Croix (X) : double-cliquez dans une case"},
    {Tool::Mark, int(MarkShape::Check), L"Coche (C)"},
    {Tool::Mark, int(MarkShape::Disc), L"Rond plein (O)"},
    {Tool::Mark, int(MarkShape::SquareFill), L"Carré plein (Q)"},
    {Tool::Count, -1, nullptr},
    {Tool::Signature, -1, L"Signature : dessinée, écrite ou importée (S)"},
    {Tool::Initials, -1, L"Paraphe, sur une page ou sur toutes (P)"},
    {Tool::Count, -1, nullptr},
    {Tool::Pen, -1, L"Dessin à main levée (F)"},
    {Tool::Highlight, -1, L"Surligner (H)"},
    {Tool::Whiteout, -1, L"Masquer, comme au correcteur blanc (B)"},
    {Tool::Rect, -1, L"Encadrer (R)"},
    {Tool::Ellipse, -1, L"Entourer (E)"},
    {Tool::Line, -1, L"Ligne : barrer une mention (L)"},
    {Tool::Image, -1, L"Image ou tampon (I)"},
};

std::wstring FileName(const std::wstring& path) {
    size_t s = path.find_last_of(L"\\/");
    return s == std::wstring::npos ? path : path.substr(s + 1);
}

std::wstring Fmt(float v, int decimals = 1) {
    wchar_t buf[32];
    swprintf(buf, 32, L"%.*f", decimals, v);
    std::wstring s = buf;
    if (s.find(L'.') != std::wstring::npos) {
        while (s.back() == L'0')
            s.pop_back();
        if (s.back() == L'.')
            s.pop_back();
    }
    std::replace(s.begin(), s.end(), L'.', L',');
    return s;
}

// ---- Barre d'outils ----

void PaintTopBar(float w) {
    const auto& t = app->theme;
    Fill(Rect(0, 0, w, kTopH), 0, t.surface);
    app->target->DrawLine({0, kTopH - 0.5f}, {w, kTopH - 0.5f}, Brush(t.border), 1.f);

    // Droite : actions sur le fichier
    float x = w - 14;
    float y = (kTopH - 36) / 2;
    const bool narrow = w < 1180; // icônes seules, pour laisser la place aux outils
    const wchar_t *save = narrow ? L"" : L"Enregistrer", *open = narrow ? L"" : L"Ouvrir";
    x -= narrow ? 36 : TextWidth(app->button.Get(), save) + 52;
    Button(x, y, 36, save, Action::Save, -1, true, kSave, app->hasDoc, L"Enregistrer le PDF rempli (Ctrl+S)");
    x -= 8 + (narrow ? 36 : TextWidth(app->button.Get(), open) + 52);
    Button(x, y, 36, open, Action::Open, -1, false, kOpen, true, L"Ouvrir un PDF (Ctrl+O)");
    x -= 44;
    IconButton(x, y, 36, kMore, Action::More, -1, L"Aide et mises à jour");
    x -= 40;
    IconButton(x, y, 36, kPanel, Action::TogglePanel, -1, L"Afficher ou masquer la liste des éléments (F4)",
               app->settings.panel);
    x -= 46;
    IconButton(x, y, 36, kRedo, Action::Redo, -1, L"Rétablir (Ctrl+Y)", false, app->doc.CanRedo());
    x -= 38;
    IconButton(x, y, 36, kUndo, Action::Undo, -1, L"Annuler (Ctrl+Z)", false, app->doc.CanUndo());
    if (const std::wstring version = update::Available(); !version.empty()) {
        const std::wstring full = L"Mise à jour " + version, label = w < 1300 ? L"" : full;
        x -= 12 + (label.empty() ? 36 : TextWidth(app->button.Get(), label) + 52);
        Button(x, y, 36, label, Action::Update, -1, false, kDownload, true, L"Installer la version " + version, true);
    }
    float rightLimit = x - 12;

    // Outils
    float toolsW = 0;
    for (const auto& d : kTools)
        toolsW += d.tip ? 38 : 13;
    float left = 16;
    // Logo et nom du fichier
    float nameMax = rightLimit - toolsW - 70;
    auto logo = Rect(left, (kTopH - 30) / 2, left + 30, (kTopH + 30) / 2);
    Fill(logo, 8, t.accent);
    Text(L"E", app->title.Get(), logo, t.accentInk, DWRITE_TEXT_ALIGNMENT_CENTER);
    left += 40;
    if (nameMax > 60) {
        std::wstring name = app->hasDoc ? FileName(app->path) : L"Encre";
        bool dirty = app->hasDoc && app->doc.Version() != app->savedVersion;
        float nw = std::min(nameMax - 20, TextWidth(app->title.Get(), name) + 4);
        Text(name, app->title.Get(), Rect(left, 0, left + nw, kTopH), t.ink);
        if (dirty)
            app->target->FillEllipse(D2D1::Ellipse({left + nw + 8, kTopH / 2}, 3.5f, 3.5f), Brush(t.accent));
        left += nw + 26;
    }
    x = std::max(left, std::min((w - toolsW) / 2, rightLimit - toolsW));
    for (int i = 0; i < int(std::size(kTools)); ++i) {
        const auto& d = kTools[i];
        if (!d.tip) {
            app->target->DrawLine({x + 6, 16}, {x + 6, kTopH - 16}, Brush(t.border), 1.f);
            x += 13;
            continue;
        }
        bool active = app->tool == d.tool && (d.mark < 0 || int(app->settings.mark) == d.mark);
        auto r = Rect(x, y, x + 36, y + 36);
        int code = int(d.tool) * 16 + d.mark + 1;
        bool hot = Hovered(Action::Tool, code);
        if (active)
            Fill(r, 8, t.accentSoft);
        else if (hot)
            Fill(r, 8, t.hover);
        DrawToolIcon(d.tool, d.mark >= 0 ? d.mark : int(app->settings.mark), r,
                     !app->hasDoc && d.tool != Tool::Select ? t.faint : active ? t.accent : t.ink);
        AddHit(r, Action::Tool, code, d.tip);
        x += 38;
    }
}

// ---- Barre de propriétés ----

enum class Ctx { None, Text, Mark, Shape, Line, Ink, Image, Mixed };

Ctx Context(Element& shown) {
    auto sel = Selected();
    if (app->edit.id)
        if (Element* e = app->doc.Find(app->edit.id)) {
            shown = *e;
            return Ctx::Text;
        }
    if (!sel.empty()) {
        Kind k = sel[0]->kind;
        bool same = std::all_of(sel.begin(), sel.end(), [&](Element* e) { return e->kind == k; });
        shown = *sel[0];
        if (!same)
            return Ctx::Mixed;
        switch (k) {
        case Kind::Text: return Ctx::Text;
        case Kind::Mark: return Ctx::Mark;
        case Kind::Shape: return Ctx::Shape;
        case Kind::Line: return Ctx::Line;
        case Kind::Ink: return Ctx::Ink;
        case Kind::Image: return Ctx::Image;
        }
    }
    shown = Proto(app->tool);
    switch (app->tool) {
    case Tool::Text:
    case Tool::Date: return Ctx::Text;
    case Tool::Mark: return Ctx::Mark;
    case Tool::Highlight:
    case Tool::Whiteout:
    case Tool::Rect:
    case Tool::Ellipse: return Ctx::Shape;
    case Tool::Line: return Ctx::Line;
    case Tool::Pen: return Ctx::Ink;
    default: return Ctx::None;
    }
}

float Label(float x, std::wstring_view s) {
    float w = TextWidth(app->caption.Get(), s);
    Text(s, app->caption.Get(), Rect(x, kTopH, x + w + 2, kTopH + kPropsH), app->theme.muted);
    return w + 8;
}

float Separator(float x) {
    app->target->DrawLine({x + 6, kTopH + 12}, {x + 6, kTopH + kPropsH - 12}, Brush(app->theme.border), 1.f);
    return 13;
}

float Toggle(float x, wchar_t glyph, std::wstring_view letter, Action a, bool on, std::wstring tip,
             IDWriteTextFormat* f = nullptr) {
    const auto& t = app->theme;
    float y = kTopH + 7;
    auto r = Rect(x, y, x + 32, y + 32);
    if (on)
        Fill(r, 7, t.accentSoft);
    else if (Hovered(a))
        Fill(r, 7, t.hover);
    if (glyph)
        Glyph(glyph, r, on ? t.accent : t.ink);
    else
        Text(letter, f ? f : app->bodyBold.Get(), r, on ? t.accent : t.ink, DWRITE_TEXT_ALIGNMENT_CENTER);
    AddHit(r, a, -1, std::move(tip));
    return 34;
}

float Stepper(float x, std::wstring_view value, float valueW, Action down, Action up, std::wstring tip,
              Action picker = Action::None) {
    const auto& t = app->theme;
    float y = kTopH + 7;
    auto r = Rect(x, y, x + valueW + 56, y + 32);
    Stroke(r, 7, t.border);
    auto minus = Rect(x, y, x + 26, y + 32);
    auto plus = Rect(r.right - 26, y, r.right, y + 32);
    if (Hovered(down))
        Fill(Deflate(minus, 2), 5, t.hover);
    if (Hovered(up))
        Fill(Deflate(plus, 2), 5, t.hover);
    Glyph(kRemove, minus, t.ink, app->iconSmall.Get());
    Glyph(kAdd, plus, t.ink, app->iconSmall.Get());
    auto mid = Rect(minus.right, y, plus.left, y + 32);
    if (picker != Action::None && Hovered(picker))
        Fill(Deflate(mid, 2), 5, t.hover);
    Text(value, app->body.Get(), mid, t.ink, DWRITE_TEXT_ALIGNMENT_CENTER);
    AddHit(minus, down, -1, tip);
    AddHit(plus, up, -1, tip);
    if (picker != Action::None)
        AddHit(mid, picker, -1, tip);
    return r.right - r.left + 6;
}

float Swatch(float x, uint32_t color, bool none, int target, std::wstring tip) {
    const auto& t = app->theme;
    float y = kTopH + 7;
    auto r = Rect(x, y, x + 46, y + 32);
    Fill(r, 7, Hovered(Action::ColorPicker, target) ? t.hover : t.surface);
    Stroke(r, 7, t.border);
    auto sw = Rect(x + 7, y + 8, x + 25, y + 24);
    if (none) {
        Stroke(sw, 4, t.muted);
        app->target->DrawLine({sw.left + 2, sw.bottom - 2}, {sw.right - 2, sw.top + 2}, Brush(t.danger), 1.4f);
    } else {
        Fill(sw, 4, Rgb(color));
        Stroke(sw, 4, WithAlpha(t.ink, 0.25f));
    }
    Glyph(kDown, Rect(x + 26, y, x + 44, y + 32), t.muted, app->iconSmall.Get());
    AddHit(r, Action::ColorPicker, target, std::move(tip));
    return 52;
}

void PaintProps(float w) {
    const auto& t = app->theme;
    auto bar = Rect(0, kTopH, w, kTopH + kPropsH);
    Fill(bar, 0, t.bg);
    app->target->DrawLine({0, bar.bottom - 0.5f}, {w, bar.bottom - 0.5f}, Brush(t.border), 1.f);
    if (!app->hasDoc)
        return;
    Element shown;
    Ctx ctx = Context(shown);
    float x = 16;
    float y = kTopH + 7;
    switch (ctx) {
    case Ctx::Text: {
        // Police
        auto r = Rect(x, y, x + 180, y + 32);
        Fill(r, 7, Hovered(Action::FontPicker) ? t.hover : t.surface);
        Stroke(r, 7, t.border);
        auto fmt = MakeFormat(shown.font.c_str(), 13.f, DWRITE_FONT_WEIGHT_NORMAL);
        Text(shown.font, fmt.Get(), Rect(x + 10, y, r.right - 24, y + 32), t.ink);
        Glyph(kDown, Rect(r.right - 24, y, r.right - 4, y + 32), t.muted, app->iconSmall.Get());
        AddHit(r, Action::FontPicker, -1, L"Police");
        x += 186;
        x += Stepper(x, Fmt(shown.size), 34, Action::SizeDown, Action::SizeUp, L"Taille du texte (Ctrl+molette ou + / -)",
                     Action::SizePicker);
        x += Separator(x);
        auto serif = MakeFormat(L"Georgia", 15.f, DWRITE_FONT_WEIGHT_BOLD);
        x += Toggle(x, 0, L"G", Action::Bold, shown.bold, L"Gras (Ctrl+B)", serif.Get());
        auto it = MakeFormat(L"Georgia", 15.f, DWRITE_FONT_WEIGHT_NORMAL);
        it->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        ComPtr<IDWriteTextFormat> italic;
        app->dwrite->CreateTextFormat(L"Georgia", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_ITALIC,
                                      DWRITE_FONT_STRETCH_NORMAL, 15.f, L"fr-fr", &italic);
        italic->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        x += Toggle(x, 0, L"I", Action::Italic, shown.italic, L"Italique (Ctrl+I)", italic.Get());
        {
            float before = x;
            x += Toggle(x, 0, L"S", Action::Underline, shown.underline, L"Souligné (Ctrl+U)", it.Get());
            app->target->DrawLine({before + 11, y + 24}, {before + 21, y + 24},
                                  Brush(shown.underline ? t.accent : t.ink), 1.2f);
        }
        {
            float before = x;
            x += Toggle(x, 0, L"ab", Action::Strike, shown.strike, L"Barré", app->body.Get());
            app->target->DrawLine({before + 8, y + 17}, {before + 24, y + 17}, Brush(shown.strike ? t.accent : t.ink),
                                  1.2f);
        }
        x += Separator(x);
        x += Swatch(x, shown.color, false, 0, L"Couleur du texte");
        x += Separator(x);
        if (!shown.autoWidth) {
            x += Toggle(x, kAlignL, L"", Action::Align, shown.align == 0, L"Aligner à gauche") - 0;
            app->hits.back().index = 0;
            x += Toggle(x, kAlignC, L"", Action::Align, shown.align == 1, L"Centrer");
            app->hits.back().index = 1;
            x += Toggle(x, kAlignR, L"", Action::Align, shown.align == 2, L"Aligner à droite");
            app->hits.back().index = 2;
            x += Separator(x);
        }
        if (x < w - 520) {
            x += Label(x, L"Lettres");
            x += Stepper(x, Fmt(shown.spacing), 30, Action::SpacingDown, Action::SpacingUp,
                         L"Espacement des lettres : pour remplir les cases une par une (code postal, IBAN…)");
            x += Label(x, L"Lignes");
            x += Stepper(x, Fmt(shown.leading, 2), 34, Action::LeadingDown, Action::LeadingUp, L"Interligne");
        }
        if (x < w - 300) {
            x += Toggle(x, 0, L"Fond", Action::FillToggle, shown.hasFill,
                        L"Fond coloré derrière le texte (pour masquer ce qu'il y a dessous)", app->caption.Get()) +
                 8;
            if (shown.hasFill)
                x += Swatch(x, shown.fill, false, 1, L"Couleur du fond");
        }
        break;
    }
    case Ctx::Mark: {
        x += Label(x, L"Forme");
        for (int m = 0; m < int(MarkShape::Count); ++m) {
            auto r = Rect(x, y, x + 32, y + 32);
            bool on = shown.mark == MarkShape(m);
            if (on)
                Fill(r, 7, t.accentSoft);
            else if (Hovered(Action::MarkShape, m))
                Fill(r, 7, t.hover);
            DrawToolIcon(Tool::Mark, m, r, on ? t.accent : t.ink);
            static const wchar_t* names[] = {L"Croix", L"Coche", L"Carré plein", L"Carré", L"Rond plein", L"Cercle",
                                             L"Tiret"};
            AddHit(r, Action::MarkShape, m, names[m]);
            x += 34;
        }
        x += Separator(x);
        x += Label(x, L"Taille");
        float size = app->selection.empty() ? app->settings.markSize : std::min(shown.w, shown.h);
        x += Stepper(x, Fmt(size), 34, Action::MarkSizeDown, Action::MarkSizeUp, L"Taille de la marque (points)");
        x += Separator(x);
        x += Swatch(x, shown.color, false, 0, L"Couleur");
        break;
    }
    case Ctx::Shape:
    case Ctx::Line:
    case Ctx::Ink: {
        x += Swatch(x, shown.color, ctx == Ctx::Shape && !shown.stroked, 0,
                    ctx == Ctx::Shape ? L"Couleur du contour" : L"Couleur du trait");
        if (ctx == Ctx::Shape) {
            x += Label(x, L"Remplissage");
            x += Swatch(x, shown.fill, !shown.filled, 1, L"Couleur de remplissage");
        }
        x += Separator(x);
        x += Label(x, L"Épaisseur");
        float lw = ctx == Ctx::Ink ? (app->selection.empty() ? app->settings.penWidth : shown.inkWidth * shown.h)
                                   : shown.lineWidth;
        x += Stepper(x, Fmt(lw), 34, Action::LineWidthDown, Action::LineWidthUp, L"Épaisseur du trait (points)");
        x += Separator(x);
        x += Label(x, L"Opacité");
        x += Stepper(x, Fmt(shown.opacity * 100, 0) + L" %", 46, Action::OpacityDown, Action::OpacityUp, L"Opacité");
        break;
    }
    case Ctx::Image:
        x += Label(x, L"Opacité");
        x += Stepper(x, Fmt(shown.opacity * 100, 0) + L" %", 46, Action::OpacityDown, Action::OpacityUp, L"Opacité");
        if (shown.role == "signature" || shown.role == "initials") {
            x += Separator(x);
            x += Button(x, y, 32, L"Changer", Action::ChangeSignature, -1, false, 0, true,
                        L"Choisir ou créer une autre signature") +
                 6;
        }
        break;
    case Ctx::Mixed:
        Text(std::to_wstring(app->selection.size()) + L" éléments sélectionnés", app->body.Get(),
             Rect(x, kTopH, x + 300, kTopH + kPropsH), t.muted);
        x += 220;
        break;
    case Ctx::None: {
        const wchar_t* hint = app->tool == Tool::Signature || app->tool == Tool::Initials
                                  ? L"Cliquez sur la page pour poser la signature. Échap pour annuler."
                              : app->tool == Tool::Image ? L"Cliquez sur la page pour poser l'image."
                                                         : L"Double-cliquez sur la page pour poser, un clic pour sélectionner.  "
                                                           L"Astuce : T texte, X croix, C coche, S signature, "
                                                           L"Tab pour passer d'un champ à l'autre.";
        Text(hint, app->body.Get(), Rect(x, kTopH, w - 380, kTopH + kPropsH), t.muted);
        break;
    }
    }
    if (ctx == Ctx::Ink && !app->selection.empty() && (shown.role == "signature" || shown.role == "initials")) {
        x += Separator(x);
        Button(x, y, 32, L"Changer", Action::ChangeSignature, -1, false, 0, true, L"Choisir une autre signature");
    }

    // À droite : aimant, puis actions sur la sélection
    float rx = w - 14;
    if (!app->selection.empty() && !app->edit.id) {
        rx -= TextWidth(app->button.Get(), L"Supprimer") + 52;
        Button(rx, y, 32, L"Supprimer", Action::Delete, -1, false, kDelete, true, L"Supprimer (Suppr)");
        rx -= 6 + 38;
        IconButton(rx, y, 32, kPages, Action::AllPages, -1,
                   L"Copier sur toutes les pages (pratique pour les paraphes)");
        rx -= 4 + 32;
        IconButton(rx, y, 32, kFront, Action::Front, -1, L"Premier plan");
        rx -= 4 + TextWidth(app->button.Get(), L"Dupliquer") + 52;
        Button(rx, y, 32, L"Dupliquer", Action::Duplicate, -1, false, kCopy, true,
               L"Dupliquer (Ctrl+D, ou Alt + glisser)");
    } else if (ctx == Ctx::Text || ctx == Ctx::Mark) {
        rx -= TextWidth(app->button.Get(), L"Aimant") + 52;
        Button(rx, y, 32, L"Aimant", Action::SnapToggle, -1, false, kMagnet, true,
               L"Aimanter aux cases et aux lignes du document (maintenir Alt pour l'ignorer)", app->settings.snap);
    }
}

// ---- Panneau des éléments ----

void KindIcon(const Element& e, D2D1_RECT_F r, D2D1_COLOR_F c) {
    switch (e.kind) {
    case Kind::Text:
        DrawToolIcon(e.role == "field" ? Tool::Rect : Tool::Text, 0, r, c);
        break;
    case Kind::Mark:
        DrawToolIcon(Tool::Mark, int(e.mark), r, c);
        break;
    case Kind::Shape:
        DrawToolIcon(e.multiply ? Tool::Highlight
                     : e.filled && e.fill == 0xFFFFFF && !e.stroked ? Tool::Whiteout
                     : e.shape == ShapeKind::Ellipse                ? Tool::Ellipse
                                                                    : Tool::Rect,
                     0, r, c);
        break;
    case Kind::Line:
        DrawToolIcon(Tool::Line, 0, r, c);
        break;
    case Kind::Ink:
        DrawToolIcon(e.role == "initials" ? Tool::Initials : e.role == "signature" ? Tool::Signature : Tool::Pen, 0, r,
                     c);
        break;
    case Kind::Image:
        DrawToolIcon(e.role == "initials" ? Tool::Initials : e.role == "signature" ? Tool::Signature : Tool::Image, 0,
                     r, c);
        break;
    }
}

void PaintPanel(float w, float h) {
    const auto& t = app->theme;
    auto panel = Rect(w - kPanelW, kTopH + kPropsH, w, h);
    app->panelRect = panel;
    Fill(panel, 0, t.surface);
    app->target->DrawLine({panel.left + 0.5f, panel.top}, {panel.left + 0.5f, panel.bottom}, Brush(t.border), 1.f);
    float x = panel.left + 16, right = panel.right - 16;
    auto order = PanelOrder();
    Text(L"Éléments", app->title.Get(), Rect(x, panel.top + 8, right, panel.top + 44), t.ink);
    if (!order.empty()) {
        std::wstring count = std::to_wstring(order.size());
        float cw = TextWidth(app->captionBold.Get(), count) + 14;
        auto badge = Rect(x + TextWidth(app->title.Get(), L"Éléments") + 8, panel.top + 17,
                          x + TextWidth(app->title.Get(), L"Éléments") + 8 + cw, panel.top + 35);
        Fill(badge, 9, t.accentSoft);
        Text(count, app->captionBold.Get(), badge, t.accent, DWRITE_TEXT_ALIGNMENT_CENTER);
        int empties = 0;
        for (const auto& e : app->doc.elements)
            if (e.kind == Kind::Text && e.text.empty())
                ++empties;
        if (empties) {
            float bw = TextWidth(app->button.Get(), L"Suivant") + 40;
            Button(right - bw, panel.top + 10, 30, L"Suivant", Action::PanelNext, -1, false, kRight, true,
                   L"Aller au prochain champ vide (Tab)");
        }
    }
    float top = panel.top + 50;
    float bottom = panel.bottom;
    // Carte « champs du formulaire »
    if (!app->fields.empty()) {
        bool prepared = std::any_of(app->doc.elements.begin(), app->doc.elements.end(),
                                    [](const Element& e) { return e.role == "field"; });
        if (!prepared) {
            auto card = Rect(x, bottom - 118, right, bottom - 14);
            Fill(card, 10, t.accentSoft);
            int textFields = int(std::count_if(app->fields.begin(), app->fields.end(),
                                               [](const FormField& f) { return !f.checkbox; }));
            Text(L"Formulaire détecté", app->bodyBold.Get(), Rect(card.left + 14, card.top + 8, card.right - 10, card.top + 32),
                 t.ink);
            Text(std::to_wstring(textFields) + L" champs à remplir dans ce PDF.", app->caption.Get(),
                 Rect(card.left + 14, card.top + 30, card.right - 10, card.top + 50), t.muted);
            Button(card.left + 14, card.bottom - 44, 32, L"Préparer les champs", Action::PanelFields, -1, true, 0,
                   true, L"Crée une zone de texte sur chaque champ : remplissez-les avec Tab");
            bottom = card.top - 6;
        }
    }
    auto list = Rect(panel.left, top, panel.right, bottom);
    app->target->PushAxisAlignedClip(list, D2D1_ANTIALIAS_MODE_ALIASED);
    float y = top - app->panelScroll;
    if (order.empty()) {
        const wchar_t* lines[] = {L"Rien pour l'instant.",
                                  L"",
                                  L"1. Choisissez un outil en haut.",
                                  L"2. Double-cliquez sur la page.",
                                  L"3. Enregistrez : le PDF d'origine",
                                  L"    n'est jamais modifié.",
                                  L"",
                                  L"Tout ce que vous ajoutez apparaît",
                                  L"ici : un clic pour y aller,",
                                  L"survolez pour dupliquer ou supprimer."};
        for (const wchar_t* l : lines) {
            Text(l, app->body.Get(), Rect(x, y, right, y + 22), t.muted);
            y += 22;
        }
    }
    int lastPage = -1;
    for (int i = 0; i < int(order.size()); ++i) {
        const Element* e = app->doc.Find(order[size_t(i)]);
        if (!e)
            continue;
        if (e->page != lastPage) {
            lastPage = e->page;
            Text(L"PAGE " + std::to_wstring(e->page + 1), app->captionBold.Get(), Rect(x, y + 6, right, y + 28), t.faint);
            y += 30;
        }
        auto row = Rect(panel.left + 8, y, panel.right - 8, y + 44);
        if (row.bottom >= top && row.top <= bottom) {
            bool sel = IsSelected(e->id);
            bool hot = Contains(row, app->mouse) && Contains(list, app->mouse);
            if (sel)
                Fill(row, 8, t.accentSoft);
            else if (hot)
                Fill(row, 8, t.hover);
            auto ic = Rect(row.left + 6, row.top + 6, row.left + 38, row.top + 38);
            Fill(ic, 7, sel ? t.surface : t.bg);
            KindIcon(*e, ic, e->kind == Kind::Text || e->kind == Kind::Mark ? Rgb(e->color) : t.ink);
            float actionsW = hot ? 64.f : 0.f;
            std::wstring label = ElementLabel(*e);
            Text(label, app->body.Get(), Rect(ic.right + 10, row.top + 3, row.right - 8 - actionsW, row.top + 24),
                 e->kind == Kind::Text && e->text.empty() ? t.faint : t.ink);
            std::wstring sub;
            switch (e->kind) {
            case Kind::Text:
                sub = e->font + L" · " + Fmt(e->size) + L" pt";
                break;
            case Kind::Mark:
                sub = L"Marque · " + Fmt(std::min(e->w, e->h)) + L" pt";
                break;
            default:
                sub = Fmt(std::fabs(e->w), 0) + L" × " + Fmt(std::fabs(e->h), 0) + L" pt";
            }
            Text(sub, app->caption.Get(), Rect(ic.right + 10, row.top + 22, row.right - 8 - actionsW, row.top + 40),
                 t.muted);
            AddHit(row, Action::PanelItem, i);
            if (hot) {
                auto del = Rect(row.right - 34, row.top + 7, row.right - 4, row.top + 37);
                auto dup = Rect(row.right - 66, row.top + 7, row.right - 36, row.top + 37);
                if (Hovered(Action::PanelDup, i))
                    Fill(dup, 6, t.surface);
                if (Hovered(Action::PanelDel, i))
                    Fill(del, 6, t.surface);
                Glyph(kCopy, dup, t.ink, app->iconSmall.Get());
                Glyph(kDelete, del, t.danger, app->iconSmall.Get());
                AddHit(dup, Action::PanelDup, i, L"Dupliquer");
                AddHit(del, Action::PanelDel, i, L"Supprimer");
            }
        }
        y += 46;
    }
    app->panelContentH = y + app->panelScroll - top + 10;
    app->target->PopAxisAlignedClip();
    float maxScroll = std::max(0.f, app->panelContentH - (bottom - top));
    if (app->panelScroll > maxScroll)
        app->panelScroll = maxScroll;
    if (maxScroll > 0) {
        float trackH = bottom - top;
        float thumbH = std::max(30.f, trackH * trackH / app->panelContentH);
        float thumbY = top + (trackH - thumbH) * (app->panelScroll / maxScroll);
        Fill(Rect(panel.right - 6, thumbY, panel.right - 2, thumbY + thumbH), 2, WithAlpha(t.muted, 0.4f));
    }
}

// ---- Barre de zoom et notifications ----

void PaintZoomBar() {
    const auto& t = app->theme;
    auto c = app->canvas;
    std::wstring pages = std::to_wstring(CurrentPage() + 1) + L" / " + std::to_wstring(app->pages.size());
    std::wstring zoom = Fmt(app->zoom * 100, 0) + L" %";
    float pw = std::max(56.f, TextWidth(app->bodyBold.Get(), pages) + 16);
    float zw = 58;
    float w = 32 + pw + 32 + 13 + 32 + zw + 32 + 32 + 16;
    float x = (c.left + c.right - w) / 2, y = c.bottom - 54;
    auto r = Rect(x, y, x + w, y + 40);
    Fill(Rect(r.left, r.top + 2, r.right, r.bottom + 2), 20, t.shadow);
    Fill(r, 20, t.surface);
    Stroke(r, 20, t.border);
    x += 8;
    y += 4;
    x += IconButton(x, y, 32, kLeft, Action::PrevPage, -1, L"Page précédente (Page préc.)");
    Text(pages, app->bodyBold.Get(), Rect(x, y, x + pw, y + 32), t.ink, DWRITE_TEXT_ALIGNMENT_CENTER);
    x += pw;
    x += IconButton(x, y, 32, kRight, Action::NextPage, -1, L"Page suivante (Page suiv.)");
    app->target->DrawLine({x + 6, y + 8}, {x + 6, y + 24}, Brush(t.border), 1.f);
    x += 13;
    x += IconButton(x, y, 32, kRemove, Action::ZoomOut, -1, L"Zoom arrière (Ctrl -)");
    Text(zoom, app->body.Get(), Rect(x, y, x + zw, y + 32), t.ink, DWRITE_TEXT_ALIGNMENT_CENTER);
    x += zw;
    x += IconButton(x, y, 32, kAdd, Action::ZoomIn, -1, L"Zoom avant (Ctrl +)");
    IconButton(x, y, 32, kFit, Action::ZoomFit, -1, L"Ajuster à la largeur (Ctrl 0)");
}

void PaintToast() {
    auto& toast = app->toast;
    if (toast.text.empty() || GetTickCount64() > toast.until)
        return;
    const auto& t = app->theme;
    auto c = app->canvas;
    float tw = TextWidth(app->body.Get(), toast.text);
    float aw = toast.action.empty() ? 0 : TextWidth(app->bodyBold.Get(), toast.action) + 24;
    float w = std::min(c.right - c.left - 40, 16 + 24 + tw + aw + 40);
    float x = c.left + 20, y = c.bottom - 104;
    auto r = Rect(x, y, x + w, y + 42);
    Fill(Rect(r.left, r.top + 2, r.right, r.bottom + 2), 10, t.shadow);
    Fill(r, 10, app->dark ? t.hover : Hex(0x1D2737));
    D2D1_COLOR_F ink = app->dark ? t.ink : Hex(0xFFFFFF);
    wchar_t g = toast.kind == 2 ? kWarn : toast.kind == 1 ? kCheck : kInfo;
    Glyph(g, Rect(x + 10, y, x + 34, y + 42), toast.kind == 2 ? t.danger : toast.kind == 1 ? t.success : ink);
    Text(toast.text, app->body.Get(), Rect(x + 40, y, r.right - aw - 36, y + 42), ink);
    if (!toast.action.empty()) {
        auto ar = Rect(r.right - aw - 34, y + 6, r.right - 34, y + 36);
        if (Hovered(Action::ToastAction))
            Fill(ar, 6, WithAlpha(ink, 0.12f));
        Text(toast.action, app->bodyBold.Get(), ar, app->dark ? t.accent : Hex(0x9CC3FF), DWRITE_TEXT_ALIGNMENT_CENTER);
        AddHit(ar, Action::ToastAction);
    }
    auto cr = Rect(r.right - 32, y + 7, r.right - 6, y + 35);
    Glyph(kClose, cr, WithAlpha(ink, 0.7f), app->iconSmall.Get());
    AddHit(cr, Action::ToastClose);
}

void PaintEmpty() {
    const auto& t = app->theme;
    auto c = app->canvas;
    float w = 480;
    int recent = int(std::min<size_t>(app->settings.recent.size(), 6));
    float h = 250 + (recent ? 40 + recent * 44.f : 0);
    float x = (c.left + c.right - w) / 2, y = std::max(c.top + 30, (c.top + c.bottom - h) / 2);
    auto card = Rect(x, y, x + w, y + h);
    Fill(Rect(card.left, card.top + 3, card.right, card.bottom + 3), 16, t.shadow);
    Fill(card, 16, t.surface);
    Stroke(card, 16, t.border);
    Glyph(kDoc, Rect(x, y + 26, x + w, y + 86), t.accent, app->iconLarge.Get());
    Text(L"Remplissez n'importe quel PDF", app->big.Get(), Rect(x, y + 96, x + w, y + 128), t.ink,
         DWRITE_TEXT_ALIGNMENT_CENTER);
    Text(L"Contrat, formulaire, rapport… Glissez-le ici, ou :", app->body.Get(), Rect(x, y + 130, x + w, y + 154),
         t.muted, DWRITE_TEXT_ALIGNMENT_CENTER);
    float bw = TextWidth(app->button.Get(), L"Ouvrir un PDF") + 52;
    Button(x + (w - bw) / 2, y + 172, 40, L"Ouvrir un PDF", Action::Open, -1, true, kOpen, true, L"Ctrl+O");
    if (recent) {
        float ry = y + 240;
        Text(L"RÉCENTS", app->captionBold.Get(), Rect(x + 24, ry, x + w, ry + 24), t.faint);
        ry += 28;
        for (int i = 0; i < recent; ++i) {
            const auto& p = app->settings.recent[size_t(i)];
            auto row = Rect(x + 12, ry, x + w - 12, ry + 42);
            if (Hovered(Action::Recent, i))
                Fill(row, 8, t.hover);
            std::wstring name = FileName(p);
            std::wstring dir = p.size() > name.size() ? p.substr(0, p.size() - name.size() - 1) : L"";
            Text(name, app->bodyBold.Get(), Rect(row.left + 12, row.top + 2, row.right - 10, row.top + 22), t.ink);
            Text(dir, app->caption.Get(), Rect(row.left + 12, row.top + 21, row.right - 10, row.top + 40), t.muted);
            AddHit(row, Action::Recent, i, p);
            ry += 44;
        }
    }
}

} // namespace

std::wstring ElementLabel(const Element& e) {
    switch (e.kind) {
    case Kind::Text: {
        if (e.text.empty())
            return e.role == "field" ? L"Champ à remplir" : L"Texte vide";
        std::wstring s = e.text.substr(0, 80);
        std::replace(s.begin(), s.end(), L'\n', L' ');
        return s;
    }
    case Kind::Mark: {
        static const wchar_t* names[] = {L"Croix", L"Coche", L"Carré plein", L"Carré", L"Rond plein", L"Cercle",
                                         L"Tiret"};
        return names[int(e.mark)];
    }
    case Kind::Shape:
        if (e.multiply)
            return L"Surlignage";
        if (e.filled && !e.stroked)
            return e.fill == 0xFFFFFF ? L"Masque blanc" : L"Rectangle plein";
        return e.shape == ShapeKind::Ellipse ? L"Entourage" : L"Cadre";
    case Kind::Line:
        return L"Ligne";
    case Kind::Ink:
        return e.role == "signature" ? L"Signature" : e.role == "initials" ? L"Paraphe" : L"Dessin";
    case Kind::Image:
        return e.role == "signature" ? L"Signature (image)" : e.role == "initials" ? L"Paraphe (image)" : L"Image";
    }
    return L"";
}

std::vector<uint32_t> PanelOrder() {
    std::vector<const Element*> v;
    for (const auto& e : app->doc.elements)
        v.push_back(&e);
    std::stable_sort(v.begin(), v.end(), [](const Element* a, const Element* b) {
        if (a->page != b->page)
            return a->page < b->page;
        Box ba = Bounds(*a), bb = Bounds(*b);
        if (std::fabs(ba.t - bb.t) > 4)
            return ba.t < bb.t;
        return ba.l < bb.l;
    });
    std::vector<uint32_t> ids;
    for (const auto* e : v)
        ids.push_back(e->id);
    return ids;
}

void PaintChrome() {
    auto size = app->target->GetSize();
    float w = size.width, h = size.height;
    if (app->hasDoc) {
        PaintZoomBar();
    } else {
        PaintEmpty();
    }
    PaintToast();
    if (app->hasDoc && app->settings.panel)
        PaintPanel(w, h);
    PaintTopBar(w);
    PaintProps(w);
}

// ---------------------------------------------------------------------------------------------
// Fenêtres surgissantes

void OpenPopup(Overlay kind, D2D1_RECT_F anchor, int target) {
    app->overlay = kind;
    app->popup = Popup();
    app->popup.target = target;
    float w = kind == Overlay::Fonts ? 300.f : kind == Overlay::Colors ? 248.f : 120.f;
    float h = kind == Overlay::Fonts ? 400.f : kind == Overlay::Colors ? (target == 1 ? 168.f : 140.f) : 360.f;
    float x = std::min(anchor.left, app->target->GetSize().width - w - 8);
    app->popup.rect = Rect(x, anchor.bottom + 4, x + w, anchor.bottom + 4 + h);
    if (kind == Overlay::Fonts) {
        if (app->families.empty())
            app->families = text::SystemFamilies();
        app->popup.items = app->families;
    }
    Invalidate();
}

void ClosePopup() {
    app->overlay = Overlay::None;
    Invalidate();
}

namespace {

std::vector<std::wstring> FilteredFonts() {
    const std::wstring& f = app->popup.filter.text;
    std::vector<std::wstring> out;
    static const wchar_t* favorites[] = {L"Arial", L"Calibri", L"Times New Roman", L"Courier New", L"Verdana",
                                         L"Segoe UI", L"Georgia", L"Segoe Script", L"Ink Free"};
    if (f.empty()) {
        for (const wchar_t* fav : favorites)
            if (std::find(app->families.begin(), app->families.end(), fav) != app->families.end())
                out.push_back(fav);
        out.push_back(L"");
    }
    for (const auto& name : app->families) {
        if (!f.empty()) {
            std::wstring a = name, b = f;
            CharLowerBuffW(a.data(), DWORD(a.size()));
            CharLowerBuffW(b.data(), DWORD(b.size()));
            if (a.find(b) == std::wstring::npos)
                continue;
        }
        out.push_back(name);
    }
    return out;
}

std::map<std::wstring, ComPtr<IDWriteTextFormat>> g_fontFormats;

IDWriteTextFormat* PreviewFormat(const std::wstring& family) {
    auto& f = g_fontFormats[family];
    if (!f)
        f = MakeFormat(family.c_str(), 15.f, DWRITE_FONT_WEIGHT_NORMAL);
    return f.Get();
}

void PaintPopupFrame(D2D1_RECT_F r) {
    const auto& t = app->theme;
    Fill(Rect(r.left, r.top + 3, r.right, r.bottom + 4), 12, t.shadow);
    Fill(r, 12, t.surface);
    Stroke(r, 12, t.border);
}

} // namespace

void PaintOverlay() {
    const auto& t = app->theme;
    auto size = app->target->GetSize();
    switch (app->overlay) {
    case Overlay::Fonts: {
        auto r = app->popup.rect;
        PaintPopupFrame(r);
        DrawLineInput(app->popup.filter, Rect(r.left + 10, r.top + 10, r.right - 10, r.top + 44), true,
                      L"Rechercher une police…");
        auto list = Rect(r.left + 4, r.top + 52, r.right - 4, r.bottom - 6);
        auto items = FilteredFonts();
        app->popup.items = items;
        app->target->PushAxisAlignedClip(list, D2D1_ANTIALIAS_MODE_ALIASED);
        float y = list.top - app->popup.scroll;
        for (int i = 0; i < int(items.size()); ++i) {
            if (items[size_t(i)].empty()) {
                app->target->DrawLine({list.left + 8, y + 5}, {list.right - 8, y + 5}, Brush(t.border), 1.f);
                y += 10;
                continue;
            }
            auto row = Rect(list.left, y, list.right, y + 34);
            if (row.bottom >= list.top && row.top <= list.bottom) {
                if (i == app->popup.hover || Hovered(Action::PopupItem, i))
                    Fill(row, 7, t.hover);
                Text(items[size_t(i)], PreviewFormat(items[size_t(i)]), Rect(row.left + 12, row.top, row.right - 8, row.bottom),
                     t.ink);
                AddHit(row, Action::PopupItem, i);
            }
            y += 34;
        }
        app->target->PopAxisAlignedClip();
        break;
    }
    case Overlay::Sizes: {
        auto r = app->popup.rect;
        PaintPopupFrame(r);
        auto list = Deflate(r, 4);
        app->target->PushAxisAlignedClip(list, D2D1_ANTIALIAS_MODE_ALIASED);
        float y = list.top - app->popup.scroll;
        for (int i = 0; i < int(std::size(kSizes)); ++i) {
            auto row = Rect(list.left, y, list.right, y + 30);
            if (Hovered(Action::PopupItem, i))
                Fill(row, 6, t.hover);
            Text(Fmt(kSizes[i]) + L" pt", app->body.Get(), Rect(row.left + 12, row.top, row.right, row.bottom), t.ink);
            AddHit(row, Action::PopupItem, i);
            y += 30;
        }
        app->target->PopAxisAlignedClip();
        break;
    }
    case Overlay::Colors: {
        auto r = app->popup.rect;
        PaintPopupFrame(r);
        float x0 = r.left + 14, y = r.top + 14;
        for (int i = 0; i < 16; ++i) {
            float x = x0 + (i % 8) * 28;
            float yy = y + (i / 8) * 28;
            auto sw = Rect(x, yy, x + 22, yy + 22);
            Fill(sw, 6, Rgb(kPalette[i]));
            Stroke(sw, 6, Hovered(Action::Swatch, i) ? t.accent : WithAlpha(t.ink, 0.2f), Hovered(Action::Swatch, i) ? 2.f : 1.f);
            AddHit(Deflate(sw, -3), Action::Swatch, i);
        }
        y += 64;
        if (app->popup.target == 1) {
            auto none = Rect(r.left + 8, y, r.right - 8, y + 28);
            if (Hovered(Action::SwatchNone))
                Fill(none, 6, t.hover);
            Text(L"Aucun", app->body.Get(), Rect(none.left + 8, none.top, none.right, none.bottom), t.ink);
            AddHit(none, Action::SwatchNone);
            y += 30;
        }
        auto custom = Rect(r.left + 8, y, r.right - 8, y + 28);
        if (Hovered(Action::SwatchCustom))
            Fill(custom, 6, t.hover);
        Text(L"Autre couleur…", app->body.Get(), Rect(custom.left + 8, custom.top, custom.right, custom.bottom), t.ink);
        AddHit(custom, Action::SwatchCustom);
        break;
    }
    case Overlay::Signature:
        PaintSignature();
        break;
    case Overlay::Password: {
        Fill(Rect(0, 0, size.width, size.height), 0, Hex(0x000000, 0.35f));
        AddHit(Rect(0, 0, size.width, size.height), Action::Backdrop);
        float w = 420, h = 200;
        float x = (size.width - w) / 2, y = (size.height - h) / 2;
        auto card = Rect(x, y, x + w, y + h);
        PaintPopupFrame(card);
        AddHit(card, Action::None);
        Text(L"Ce PDF est protégé", app->title.Get(), Rect(x + 24, y + 18, x + w - 24, y + 46), t.ink);
        Text(L"Saisissez le mot de passe pour l'ouvrir.", app->body.Get(), Rect(x + 24, y + 46, x + w - 24, y + 68),
             t.muted);
        DrawLineInput(app->pwInput, Rect(x + 24, y + 82, x + w - 24, y + 118), true, L"Mot de passe");
        AddHit(Rect(x + 24, y + 82, x + w - 24, y + 118), Action::PwInput);
        float bw = TextWidth(app->button.Get(), L"Ouvrir") + 28;
        Button(x + w - 24 - bw, y + h - 56, 36, L"Ouvrir", Action::PwOk, -1, true);
        float cw = TextWidth(app->button.Get(), L"Annuler") + 28;
        Button(x + w - 32 - bw - cw, y + h - 56, 36, L"Annuler", Action::PwCancel, -1, false);
        break;
    }
    case Overlay::Help: {
        Fill(Rect(0, 0, size.width, size.height), 0, Hex(0x000000, 0.35f));
        AddHit(Rect(0, 0, size.width, size.height), Action::HelpClose);
        float w = 760, h = 560;
        float x = (size.width - w) / 2, y = std::max(10.f, (size.height - h) / 2);
        auto card = Rect(x, y, x + w, y + h);
        PaintPopupFrame(card);
        AddHit(card, Action::None);
        Text(L"Raccourcis et astuces", app->big.Get(), Rect(x + 28, y + 18, x + w - 60, y + 56), t.ink);
        IconButton(x + w - 50, y + 18, 32, kClose, Action::HelpClose, -1, L"Fermer (Échap)");
        struct Row {
            const wchar_t* key;
            const wchar_t* what;
        };
        const Row left[] = {
            {L"V", L"Sélection"},         {L"T", L"Texte"},
            {L"D", L"Date du jour"},      {L"X  C  O  Q", L"Croix, coche, rond, carré"},
            {L"S / P", L"Signature / paraphe"}, {L"F", L"Dessin à main levée"},
            {L"H  B", L"Surligner, masquer"}, {L"R  E  L", L"Encadrer, entourer, ligne"},
            {L"I", L"Image ou tampon"},    {L"Tab", L"Champ suivant (Maj : précédent)"},
            {L"Entrée", L"Modifier le texte sélectionné"}, {L"Échap", L"Terminer, puis revenir à la sélection"},
        };
        const Row right[] = {
            {L"Ctrl+D", L"Dupliquer"},          {L"Alt + glisser", L"Dupliquer en déplaçant"},
            {L"Ctrl+C / V", L"Copier, coller (aussi d'une page à l'autre)"},
            {L"Suppr", L"Supprimer"},           {L"Flèches", L"Déplacer (Maj : ×10)"},
            {L"Ctrl+Z / Y", L"Annuler, rétablir"}, {L"Ctrl+S", L"Enregistrer"},
            {L"Ctrl + molette", L"Zoom"},       {L"Ctrl+0", L"Ajuster à la largeur"},
            {L"+ / −", L"Taille de la sélection"}, {L"Alt", L"Ignorer l'aimant"},
            {L"Espace + glisser", L"Se déplacer dans la page"},
        };
        auto column = [&](float cx, const Row* rows, int n) {
            float yy = y + 74;
            for (int i = 0; i < n; ++i) {
                float kw = TextWidth(app->captionBold.Get(), rows[i].key) + 16;
                auto k = Rect(cx, yy + 4, cx + kw, yy + 28);
                Fill(k, 6, t.bg);
                Stroke(k, 6, t.border);
                Text(rows[i].key, app->captionBold.Get(), k, t.ink, DWRITE_TEXT_ALIGNMENT_CENTER);
                Text(rows[i].what, app->body.Get(), Rect(cx + std::max(kw, 120.f) + 10, yy, cx + 360, yy + 32), t.muted);
                yy += 34;
            }
        };
        column(x + 28, left, int(std::size(left)));
        column(x + w / 2 + 6, right, int(std::size(right)));
        Text(L"Double-cliquez pour poser ou pour modifier un texte, un clic sélectionne pour déplacer et redimensionner. "
             L"Dans une case, la croix s'ajuste toute seule ; au-dessus d'une ligne pointillée, le texte s'y pose.",
             app->caption.Get(), Rect(x + 28, y + h - 46, x + w - 28, y + h - 20), t.muted);
        break;
    }
    default:
        break;
    }
    // Info-bulle
    if (app->tipVisible && !app->tip.empty() && app->drag == Drag::None) {
        float tw = std::min(420.f, TextWidth(app->caption.Get(), app->tip) + 20);
        float x = std::min(app->tipAt.x, size.width - tw - 6), y = app->tipAt.y + 22;
        if (y + 28 > size.height)
            y = app->tipAt.y - 34;
        auto r = Rect(x, y, x + tw, y + 26);
        Fill(r, 6, app->dark ? Hex(0x2E3440) : Hex(0x1D2737));
        Text(app->tip, app->caption.Get(), Rect(r.left + 10, r.top, r.right - 6, r.bottom), Hex(0xFFFFFF));
    }
}

void PopupWheel(float delta) {
    float itemH = app->overlay == Overlay::Fonts ? 34.f : 30.f;
    float count = app->overlay == Overlay::Fonts ? float(app->popup.items.size()) : float(std::size(kSizes));
    float viewH = app->popup.rect.bottom - app->popup.rect.top - (app->overlay == Overlay::Fonts ? 58 : 8);
    app->popup.scroll = std::clamp(app->popup.scroll - delta * itemH * 3, 0.f, std::max(0.f, count * itemH - viewH));
    Invalidate();
}

namespace {
void ChooseFont(const std::wstring& family) {
    if (family.empty())
        return;
    app->settings.text.font = family;
    for (Element* e : Selected())
        (void)e;
    ApplyStyle(Action::FontPicker, 0);
}
} // namespace

bool PopupKey(WPARAM key) {
    if (app->overlay == Overlay::Fonts) {
        auto& p = app->popup;
        int n = int(p.items.size());
        if (key == VK_DOWN || key == VK_UP) {
            int i = p.hover;
            do {
                i = key == VK_DOWN ? std::min(n - 1, i + 1) : std::max(0, i - 1);
            } while (i > 0 && i < n - 1 && p.items[size_t(i)].empty());
            p.hover = i;
            Invalidate();
            return true;
        }
        if (key == VK_RETURN) {
            int i = p.hover >= 0 ? p.hover : 0;
            while (i < n && p.items[size_t(i)].empty())
                ++i;
            if (i < n)
                ChooseFont(p.items[size_t(i)]);
            ClosePopup();
            return true;
        }
        if (key == VK_ESCAPE) {
            ClosePopup();
            return true;
        }
        if (LineKey(p.filter, key)) {
            p.scroll = 0;
            p.hover = -1;
            return true;
        }
        return true;
    }
    if (key == VK_ESCAPE) {
        ClosePopup();
        return true;
    }
    return false;
}

void PopupChar(wchar_t ch) {
    if (app->overlay == Overlay::Fonts) {
        LineChar(app->popup.filter, ch);
        app->popup.scroll = 0;
        app->popup.hover = -1;
    }
}

// Clic dans une fenêtre surgissante (appelé par window.cpp).
void PopupClick(Action a, int index) {
    switch (a) {
    case Action::PopupItem:
        if (app->overlay == Overlay::Fonts && index >= 0 && index < int(app->popup.items.size())) {
            ChooseFont(app->popup.items[size_t(index)]);
        } else if (app->overlay == Overlay::Sizes && index >= 0 && index < int(std::size(kSizes))) {
            app->settings.text.size = kSizes[index];
            ApplyStyle(Action::SizePicker, int(kSizes[index] * 100));
        }
        ClosePopup();
        break;
    case Action::Swatch:
        SetColor(app->popup.target, kPalette[index]);
        ClosePopup();
        break;
    case Action::SwatchNone:
        SetColor(app->popup.target, 0xFF000000u);
        ClosePopup();
        break;
    case Action::SwatchCustom: {
        ClosePopup();
        static COLORREF custom[16]{};
        CHOOSECOLORW cc{sizeof(cc)};
        cc.hwndOwner = app->hwnd;
        cc.lpCustColors = custom;
        cc.Flags = CC_FULLOPEN | CC_RGBINIT;
        if (ChooseColorW(&cc)) {
            uint32_t rgb = (GetRValue(cc.rgbResult) << 16) | (GetGValue(cc.rgbResult) << 8) | GetBValue(cc.rgbResult);
            SetColor(app->popup.target, rgb);
        }
        break;
    }
    default:
        ClosePopup();
    }
}

} // namespace encre::ui
