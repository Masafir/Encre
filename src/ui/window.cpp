// Fenêtre principale : messages, souris, clavier, glisser-déposer.
#include <windows.h>

#include <dwmapi.h>
#include <shellapi.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>

#include "core/text.h"
#include "ui/app.h"
#include "ui/update.h"

namespace encre::ui {

App* app = nullptr;

void Invalidate() {
    if (app && app->hwnd)
        InvalidateRect(app->hwnd, nullptr, FALSE);
}

namespace {

D2D1_POINT_2F DipPoint(LPARAM lp) {
    return {Dip(GET_X_LPARAM(lp)), Dip(GET_Y_LPARAM(lp))};
}

void ComputeLayout() {
    RECT rc;
    GetClientRect(app->hwnd, &rc);
    float w = Dip(rc.right), h = Dip(rc.bottom);
    float right = app->hasDoc && app->settings.panel ? w - kPanelW : w;
    auto old = app->canvas;
    app->canvas = Rect(0, kTopH + kPropsH, std::max(200.f, right), h);
    if (app->hasDoc && (old.right - old.left) != (app->canvas.right - app->canvas.left)) {
        LayoutPages();
        ClampScroll();
    }
}

void ReleaseDeviceResources() {
    app->target.Reset();
    app->brush.Reset();
    app->images.clear();
    for (auto& p : app->pages) {
        p.bitmap.Reset();
        p.bitmapW = p.requestedW = 0;
    }
}

void Paint() {
    PAINTSTRUCT ps;
    BeginPaint(app->hwnd, &ps);
    RECT rc;
    GetClientRect(app->hwnd, &rc);
    if (!app->target) {
        auto props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,
                                                  D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE),
                                                  app->dpi, app->dpi);
        if (FAILED(app->d2d->CreateHwndRenderTarget(
                props, D2D1::HwndRenderTargetProperties(app->hwnd, D2D1::SizeU(rc.right, rc.bottom)), &app->target))) {
            EndPaint(app->hwnd, &ps);
            return;
        }
        app->target->CreateSolidColorBrush(app->theme.ink, &app->brush);
        app->target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        RequestRenders();
    }
    ComputeLayout();
    app->target->BeginDraw();
    app->target->SetTransform(D2D1::Matrix3x2F::Identity());
    app->target->Clear(app->theme.bg);
    app->hits.clear();
    PaintCanvas();
    PaintChrome();
    PaintOverlay();
    if (app->target->EndDraw() == D2DERR_RECREATE_TARGET) {
        ReleaseDeviceResources();
        InvalidateRect(app->hwnd, nullptr, FALSE);
    }
    EndPaint(app->hwnd, &ps);
}

const Hit* HitAt(D2D1_POINT_2F p) {
    for (auto it = app->hits.rbegin(); it != app->hits.rend(); ++it)
        if (Contains(it->rect, p))
            return &*it;
    return nullptr;
}

bool Modal() {
    return app->overlay == Overlay::Signature || app->overlay == Overlay::Password || app->overlay == Overlay::Help;
}
bool IsPopup() {
    return app->overlay == Overlay::Fonts || app->overlay == Overlay::Colors || app->overlay == Overlay::Sizes;
}

void SaveWindowPlacement() {
    WINDOWPLACEMENT wp{sizeof(wp)};
    if (GetWindowPlacement(app->hwnd, &wp)) {
        app->settings.window = wp.rcNormalPosition;
        app->settings.maximized = wp.showCmd == SW_SHOWMAXIMIZED;
    }
    SaveSettings(app->settings);
}

void ApplyDarkTitle() {
    BOOL dark = app->dark;
    DwmSetWindowAttribute(app->hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
}

void ZoomBy(float factor) {
    auto c = app->canvas;
    SetZoom(app->zoom * factor, {(c.left + c.right) / 2, (c.top + c.bottom) / 2});
}

void GoToPage(int page) {
    page = std::clamp(page, 0, int(app->pages.size()) - 1);
    ScrollToPage(page);
}

void NextEmptyField() {
    auto order = PanelOrder();
    uint32_t cur = app->edit.id ? app->edit.id : app->selection.empty() ? 0 : app->selection[0];
    auto start = std::find(order.begin(), order.end(), cur);
    size_t n = order.size();
    size_t from = start == order.end() ? 0 : size_t(start - order.begin()) + 1;
    for (size_t k = 0; k < n; ++k) {
        const Element* e = app->doc.Find(order[(from + k) % n]);
        if (e && e->kind == Kind::Text && e->text.empty()) {
            EndEdit();
            BeginEdit(e->id, false);
            ScrollToElement(*e);
            return;
        }
    }
}

constexpr update::Product kProduct{L"Encre", L"Encre", ENCRE_VERSION};

void SearchUpdate() {
    if (update::Check(app->hwnd, kProduct) && ConfirmDiscard()) {
        update::InstallOnExit();
        SaveWindowPlacement();
        DestroyWindow(app->hwnd);
    }
}

void MoreMenu() {
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, 1, L"Raccourcis et astuces\tF1");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    update::AddToMenu(menu, 2, 3, kProduct);
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING | MF_GRAYED, 4, L"Encre " ENCRE_VERSION);
    POINT p;
    GetCursorPos(&p);
    const int pick = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTALIGN, p.x, p.y, 0, app->hwnd, nullptr);
    DestroyMenu(menu);
    if (pick == 1)
        app->overlay = Overlay::Help;
    else if (pick == 2)
        SearchUpdate();
    else if (pick == 3)
        update::SetDaily(kProduct, !update::Daily(kProduct));
}

void DoAction(const Hit& h) {
    switch (h.action) {
    case Action::Tool:
        SetTool(Tool(h.index / 16), h.index % 16 - 1);
        break;
    case Action::Open:
        OpenDialog();
        break;
    case Action::Save:
        Save(false);
        break;
    case Action::SaveAs:
        Save(true);
        break;
    case Action::Undo:
        UndoRedo(false);
        break;
    case Action::Redo:
        UndoRedo(true);
        break;
    case Action::Help:
        app->overlay = Overlay::Help;
        break;
    case Action::TogglePanel:
        app->settings.panel = !app->settings.panel;
        SaveSettings(app->settings);
        ComputeLayout();
        LayoutPages();
        ClampScroll();
        break;
    case Action::FontPicker:
        OpenPopup(Overlay::Fonts, h.rect);
        break;
    case Action::SizePicker:
        OpenPopup(Overlay::Sizes, h.rect);
        break;
    case Action::ColorPicker:
        OpenPopup(Overlay::Colors, h.rect, h.index);
        break;
    case Action::SizeDown:
    case Action::SizeUp:
    case Action::Bold:
    case Action::Italic:
    case Action::Underline:
    case Action::Strike:
    case Action::Align:
    case Action::SpacingDown:
    case Action::SpacingUp:
    case Action::LeadingDown:
    case Action::LeadingUp:
    case Action::FillToggle:
    case Action::MarkShape:
    case Action::MarkSizeDown:
    case Action::MarkSizeUp:
    case Action::LineWidthDown:
    case Action::LineWidthUp:
    case Action::OpacityDown:
    case Action::OpacityUp:
        ApplyStyle(h.action, h.index);
        break;
    case Action::SnapToggle:
        app->settings.snap = !app->settings.snap;
        SaveSettings(app->settings);
        ShowToast(app->settings.snap ? L"Aimant activé : les marques et le texte s'ajustent aux cases."
                                     : L"Aimant désactivé : placement libre.",
                  0, {}, 0, 3);
        break;
    case Action::Duplicate:
        DuplicateSelection();
        break;
    case Action::AllPages:
        CopyToAllPages();
        break;
    case Action::Delete:
        DeleteSelection();
        break;
    case Action::Front:
        BringToFront(true);
        break;
    case Action::Back:
        BringToFront(false);
        break;
    case Action::ChangeSignature: {
        auto sel = Selected();
        if (sel.size() == 1) {
            app->replaceId = sel[0]->id;
            OpenSignature(sel[0]->role == "initials");
        }
        break;
    }
    case Action::PanelItem:
    case Action::PanelDup:
    case Action::PanelDel: {
        auto order = PanelOrder();
        if (h.index < 0 || h.index >= int(order.size()))
            break;
        uint32_t id = order[size_t(h.index)];
        bool add = GetKeyState(VK_SHIFT) < 0 || GetKeyState(VK_CONTROL) < 0;
        if (h.action == Action::PanelItem) {
            EndEdit();
            if (app->tool != Tool::Select)
                app->tool = Tool::Select;
            Select(id, add);
            if (const Element* e = app->doc.Find(id))
                ScrollToElement(*e);
        } else if (h.action == Action::PanelDup) {
            Select(id);
            DuplicateSelection();
        } else {
            Select(id);
            DeleteSelection();
        }
        break;
    }
    case Action::PanelFields:
        PrepareFields();
        break;
    case Action::PanelNext:
        NextEmptyField();
        break;
    case Action::ZoomIn:
        ZoomBy(1.2f);
        break;
    case Action::ZoomOut:
        ZoomBy(1 / 1.2f);
        break;
    case Action::ZoomFit:
        ZoomFit();
        break;
    case Action::PrevPage:
        GoToPage(CurrentPage() - 1);
        break;
    case Action::NextPage:
        GoToPage(CurrentPage() + 1);
        break;
    case Action::Recent:
        if (h.index >= 0 && h.index < int(app->settings.recent.size()) && ConfirmDiscard()) {
            std::wstring p = app->settings.recent[size_t(h.index)];
            if (GetFileAttributesW(p.c_str()) == INVALID_FILE_ATTRIBUTES) {
                app->settings.recent.erase(app->settings.recent.begin() + h.index);
                SaveSettings(app->settings);
                ShowToast(L"Ce fichier n'existe plus.", 2);
            } else {
                OpenPath(p);
            }
        }
        break;
    case Action::ToastAction:
        switch (app->toast.actionId) {
        case kToastOpenFile:
            ShellExecuteW(app->hwnd, L"open", app->path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            break;
        case kToastAllPages:
            CopyToAllPages();
            return;
        case kToastUndo:
            UndoRedo(false);
            break;
        default:
            break;
        }
        app->toast.text.clear();
        break;
    case Action::ToastClose:
        app->toast.text.clear();
        break;
    case Action::PopupItem:
    case Action::Swatch:
    case Action::SwatchCustom:
    case Action::SwatchNone:
        PopupClick(h.action, h.index);
        break;
    case Action::SigTab:
    case Action::SigClear:
    case Action::SigColor:
    case Action::SigWidth:
    case Action::SigFont:
    case Action::SigImport:
    case Action::SigRemoveBg:
    case Action::SigRemember:
    case Action::SigCancel:
    case Action::SigPlace:
    case Action::SigSaved:
    case Action::SigSavedDelete:
        SignatureAction(h.action, h.index);
        break;
    case Action::Backdrop:
        if (app->overlay == Overlay::Signature)
            SignatureAction(Action::Backdrop, 0);
        else if (app->overlay == Overlay::Password)
            SubmitPassword(false);
        else
            app->overlay = Overlay::None;
        break;
    case Action::PwOk:
        SubmitPassword(true);
        break;
    case Action::PwCancel:
        SubmitPassword(false);
        break;
    case Action::Update:
        SearchUpdate();
        break;
    case Action::More:
        MoreMenu();
        break;
    case Action::HelpClose:
        app->overlay = Overlay::None;
        break;
    default:
        break;
    }
    Invalidate();
}

// ---- Souris sur la zone de travail ----

void FinishInk() {
    Element& c = app->creating;
    if (c.strokes.empty() || c.strokes[0].empty())
        return;
    // Points absolus (points de page) → boîte englobante et coordonnées normalisées.
    float pen = app->settings.penWidth;
    std::vector<std::vector<Pt>> strokes = c.strokes;
    int page = c.page;
    Element* prev = app->doc.Find(app->lastInkId);
    bool merge = prev && prev->kind == Kind::Ink && prev->role.empty() && prev->page == page &&
                 GetTickCount64() - app->lastInkTick < 1500;
    if (merge) {
        // Convertit les traits existants en coordonnées absolues pour les fusionner.
        std::vector<std::vector<Pt>> abs;
        for (const auto& s : prev->strokes) {
            std::vector<Pt> v;
            for (const auto& p : s)
                v.push_back({prev->x + p.x * prev->w, prev->y + p.y * prev->h});
            abs.push_back(std::move(v));
        }
        abs.insert(abs.end(), strokes.begin(), strokes.end());
        strokes = std::move(abs);
    }
    float l = 1e9f, t = 1e9f, r = -1e9f, b = -1e9f;
    for (const auto& s : strokes)
        for (const auto& p : s) {
            l = std::min(l, p.x);
            t = std::min(t, p.y);
            r = std::max(r, p.x);
            b = std::max(b, p.y);
        }
    l -= pen;
    t -= pen;
    r += pen;
    b += pen;
    Element e = Proto(Tool::Pen);
    e.page = page;
    e.x = l;
    e.y = t;
    e.w = std::max(1.f, r - l);
    e.h = std::max(1.f, b - t);
    e.inkWidth = pen / e.h;
    for (const auto& s : strokes) {
        std::vector<Pt> v;
        for (const auto& p : s)
            v.push_back({(p.x - l) / e.w, (p.y - t) / e.h});
        e.strokes.push_back(std::move(v));
    }
    if (merge) {
        e.color = prev->color;
        e.opacity = prev->opacity;
        e.id = prev->id;
        *prev = e;
    } else {
        app->lastInkId = app->doc.Add(std::move(e)).id;
    }
    app->lastInkTick = GetTickCount64();
    MarkChanged();
}

void ApplyResize(Pt pt) {
    if (app->selection.size() != 1 || app->dragStart.empty())
        return;
    Element* e = app->doc.Find(app->selection[0]);
    if (!e)
        return;
    const Element& s = app->dragStart[0];
    bool shift = GetKeyState(VK_SHIFT) < 0;
    int h = app->handle;
    if (e->kind == Kind::Line) {
        float x2 = s.x + s.w, y2 = s.y + s.h;
        if (h == 0) {
            e->x = pt.x;
            e->y = pt.y;
        } else {
            x2 = pt.x;
            y2 = pt.y;
        }
        if (shift) { // horizontale, verticale ou 45°
            float ax = h == 0 ? x2 : s.x, ay = h == 0 ? y2 : s.y;
            float bx = h == 0 ? e->x : x2, by = h == 0 ? e->y : y2;
            float dx = bx - ax, dy = by - ay, len = std::sqrt(dx * dx + dy * dy);
            float ang = std::round(std::atan2(dy, dx) / (3.14159265f / 4)) * (3.14159265f / 4);
            bx = ax + len * std::cos(ang);
            by = ay + len * std::sin(ang);
            if (h == 0) {
                e->x = bx;
                e->y = by;
            } else {
                x2 = bx;
                y2 = by;
            }
        }
        e->w = x2 - e->x;
        e->h = y2 - e->y;
        return;
    }
    if (e->kind == Kind::Text) {
        if (h == 3) {
            e->autoWidth = false;
            e->w = std::max(e->size, pt.x - s.x);
        } else if (h == 7) {
            float right = s.x + s.w;
            e->autoWidth = false;
            e->x = std::min(pt.x, right - s.size);
            e->w = right - e->x;
        } else if (h == 4) {
            float k = std::max(0.1f, (pt.x - s.x) / std::max(1.f, s.w));
            e->size = std::clamp(std::round(s.size * k * 2) / 2, 4.f, 200.f);
            if (!s.autoWidth)
                e->w = s.w * e->size / s.size;
        }
        text::Measure(*e);
        return;
    }
    float l = s.x, t = s.y, r = s.x + s.w, b = s.y + s.h;
    bool left = h == 0 || h == 6 || h == 7, right = h == 2 || h == 3 || h == 4;
    bool top = h == 0 || h == 1 || h == 2, bottom = h == 4 || h == 5 || h == 6;
    if (left)
        l = std::min(pt.x, r - 2);
    if (right)
        r = std::max(pt.x, l + 2);
    if (top)
        t = std::min(pt.y, b - 2);
    if (bottom)
        b = std::max(pt.y, t + 2);
    bool keep = e->KeepsAspect() != shift; // Maj inverse le comportement
    if (keep && (left || right) && (top || bottom) && s.w > 0 && s.h > 0) {
        float aspect = s.w / s.h;
        float w = r - l, hh = b - t;
        if (w / hh > aspect)
            w = hh * aspect;
        else
            hh = w / aspect;
        if (left)
            l = r - w;
        else
            r = l + w;
        if (top)
            t = b - hh;
        else
            b = t + hh;
    }
    e->x = l;
    e->y = t;
    e->w = r - l;
    e->h = b - t;
}

// Aimantation des déplacements : bords et centres des autres éléments de la page.
void SnapMove(float& dxPt, float& dyPt, int page) {
    app->guideX = app->guideY = -1;
    if (app->dragStart.empty() || GetKeyState(VK_MENU) < 0)
        return;
    const Element& s = app->dragStart[0];
    if (s.page != page)
        return;
    Box b = Bounds(s);
    float tol = 4.f / Scale();
    float bestX = tol, bestY = tol, adjX = 0, adjY = 0;
    float gx = -1, gy = -1;
    float xs[3] = {b.l + dxPt, (b.l + b.r) / 2 + dxPt, b.r + dxPt};
    float ys[3] = {b.t + dyPt, (b.t + b.b) / 2 + dyPt, b.b + dyPt};
    for (const auto& o : app->doc.elements) {
        if (o.page != page || IsSelected(o.id))
            continue;
        Box ob = Bounds(o);
        float oxs[3] = {ob.l, (ob.l + ob.r) / 2, ob.r};
        float oys[3] = {ob.t, (ob.t + ob.b) / 2, ob.b};
        for (float x : xs)
            for (float ox : oxs)
                if (std::fabs(ox - x) < bestX) {
                    bestX = std::fabs(ox - x);
                    adjX = ox - x;
                    gx = ox;
                }
        for (float y : ys)
            for (float oy : oys)
                if (std::fabs(oy - y) < bestY) {
                    bestY = std::fabs(oy - y);
                    adjY = oy - y;
                    gy = oy;
                }
    }
    dxPt += adjX;
    dyPt += adjY;
    if (gx >= 0)
        app->guideX = ToScreen(page, {gx, 0}).x;
    if (gy >= 0)
        app->guideY = ToScreen(page, {0, gy}).y;
}

void CanvasDown(D2D1_POINT_2F p, bool dbl) {
    bool shift = GetKeyState(VK_SHIFT) < 0, alt = GetKeyState(VK_MENU) < 0;
    app->pressDip = app->lastDip = p;
    app->dragMoved = false;
    app->dragDuplicated = false;
    app->guideX = app->guideY = -1;
    if (app->spaceDown) {
        app->drag = Drag::Pan;
        SetCapture(app->hwnd);
        return;
    }
    int page = PageAt(p, false);
    if (app->placing) {
        if (page < 0)
            return;
        Element e = *app->placing;
        Pt pt = ToPage(page, p);
        e.page = page;
        e.x = pt.x - e.w / 2;
        e.y = pt.y - e.h / 2;
        app->doc.Checkpoint();
        bool initials = e.role == "initials";
        uint32_t id = app->doc.Add(std::move(e)).id;
        app->selection = {id};
        app->placing.reset();
        app->tool = Tool::Select;
        MarkChanged();
        if (initials && app->pages.size() > 1)
            ShowToast(L"Paraphe posé.", 1, L"Parapher toutes les pages", kToastAllPages, 10);
        return;
    }
    app->pressPage = page;
    if (page >= 0)
        app->pressPt = ToPage(page, p);

    // Édition de texte en cours : clic dans le texte = déplacer le curseur.
    if (app->edit.id) {
        if (const Element* e = app->doc.Find(app->edit.id); e && Contains(Deflate(ElementRect(*e), -4), p)) {
            if (dbl) {
                EditMouse(p, false);
                auto& ed = app->edit;
                ed.anchor = PrevWord(e->text, ed.caret);
                ed.caret = NextWord(e->text, ed.caret);
                while (ed.caret > ed.anchor && iswspace(e->text[ed.caret - 1]))
                    --ed.caret;
                Invalidate();
                return;
            }
            EditMouse(p, shift);
            app->drag = Drag::TextSelect;
            SetCapture(app->hwnd);
            return;
        }
        EndEdit();
    }

    // Un clic sélectionne (on peut alors déplacer et redimensionner) ; un double-clic pose l'objet
    // de l'outil courant ou ouvre l'édition d'un texte. Seul le stylo trace dès l'appui.
    if (app->tool != Tool::Pen) {
        // Au double-clic, l'objet passe avant ses poignées (sur une petite croix, elles la recouvrent).
        int handle = dbl && HitElement(p) ? -1 : HitHandle(p);
        if (handle >= 0) {
            app->drag = Drag::Resize;
            app->handle = handle;
            app->dragStart.clear();
            app->dragStart.push_back(*app->doc.Find(app->selection[0]));
            SetCapture(app->hwnd);
            return;
        }
        uint32_t id = HitElement(p);
        if (id) {
            const Element* e = app->doc.Find(id);
            if (dbl && e && e->kind == Kind::Text) {
                BeginEdit(id, false, &p);
                return;
            }
            if (dbl && e && e->kind == Kind::Mark && page >= 0) {
                PlaceAt(Tool::Mark, page, app->pressPt, true); // double-clic sur une marque : on la retire
                return;
            }
            bool wasSelected = IsSelected(id);
            if (shift) {
                Select(id, true);
            } else if (!wasSelected) {
                Select(id);
            }
            app->drag = Drag::Move;
            app->dragStart.clear();
            for (Element* s : Selected())
                app->dragStart.push_back(*s);
            app->handle = -1;
            SetCapture(app->hwnd);
            (void)alt;
            return;
        }
        if (dbl && page >= 0) {
            // Double-clic dans le vide : on pose l'objet de l'outil (du texte avec la sélection).
            PlaceAt(app->tool == Tool::Select ? Tool::Text : app->tool, page, app->pressPt, true);
            return;
        }
        if (!shift)
            SelectNone();
        if (app->tool == Tool::Select) {
            app->drag = Drag::Rubber;
            app->rubber = Rect(p.x, p.y, p.x, p.y);
            SetCapture(app->hwnd);
            return;
        }
    }

    if (page < 0)
        return;
    // Les autres outils créent aussi par glisser (cadre de texte, rectangle, ligne…).
    app->creating = Proto(app->tool);
    app->creating.page = page;
    if (app->tool == Tool::Pen) {
        app->creating.kind = Kind::Ink;
        app->creating.x = app->creating.y = 0;
        app->creating.w = app->creating.h = 1;
        app->creating.strokes = {{app->pressPt}};
        app->creating.inkWidth = app->settings.penWidth;
        app->drag = Drag::Ink;
    } else {
        app->creating.x = app->pressPt.x;
        app->creating.y = app->pressPt.y;
        app->creating.w = app->creating.h = 0;
        app->drag = Drag::Create;
    }
    SetCapture(app->hwnd);
}

void CanvasMove(D2D1_POINT_2F p) {
    float dx = p.x - app->pressDip.x, dy = p.y - app->pressDip.y;
    if (!app->dragMoved && dx * dx + dy * dy >= 9)
        app->dragMoved = true;
    switch (app->drag) {
    case Drag::Pan:
        app->scrollX -= p.x - app->lastDip.x;
        app->scrollY -= p.y - app->lastDip.y;
        ClampScroll();
        RequestRenders();
        break;
    case Drag::Move: {
        if (!app->dragMoved)
            break;
        if (app->handle != -3) { // premier déplacement : instantané (et duplication avec Alt)
            app->doc.Checkpoint();
            if (GetKeyState(VK_MENU) < 0) {
                std::vector<uint32_t> copies;
                for (const auto& s : app->dragStart) {
                    Element c = s;
                    c.id = 0;
                    copies.push_back(app->doc.Add(std::move(c)).id);
                }
                app->selection = copies;
                app->dragDuplicated = true;
            }
            app->handle = -3;
        }
        int target = PageAt(p, true);
        bool samePage = std::all_of(app->dragStart.begin(), app->dragStart.end(),
                                    [&](const Element& s) { return s.page == app->dragStart[0].page; });
        if (!samePage || target < 0)
            target = app->dragStart[0].page;
        float sdx = dx / Scale(), sdy = dy / Scale();
        if (target == app->dragStart[0].page)
            SnapMove(sdx, sdy, target);
        else
            app->guideX = app->guideY = -1;
        auto sel = Selected();
        for (size_t i = 0; i < sel.size() && i < app->dragStart.size(); ++i) {
            const Element& s = app->dragStart[i];
            Element* e = sel[i];
            auto at = ToScreen(s.page, {s.x, s.y});
            int pg = samePage ? target : s.page;
            Pt np = ToPage(pg, {at.x + sdx * Scale(), at.y + sdy * Scale()});
            e->page = pg;
            e->x = np.x;
            e->y = np.y;
        }
        MarkChanged();
        break;
    }
    case Drag::Resize:
        if (app->dragMoved) {
            if (app->handle >= 0 && app->dragStart.size() == 1 && !app->dragDuplicated) {
                app->doc.Checkpoint();
                app->dragDuplicated = true; // drapeau réutilisé : instantané déjà pris
            }
            ApplyResize(ToPage(app->dragStart[0].page, p));
            MarkChanged();
        }
        break;
    case Drag::Create: {
        Pt q = ToPage(app->creating.page, p);
        Element& c = app->creating;
        float w = q.x - app->pressPt.x, h = q.y - app->pressPt.y;
        if (c.kind == Kind::Line) {
            if (GetKeyState(VK_SHIFT) < 0) {
                float len = std::sqrt(w * w + h * h);
                float ang = std::round(std::atan2(h, w) / (3.14159265f / 4)) * (3.14159265f / 4);
                w = len * std::cos(ang);
                h = len * std::sin(ang);
            } else if (std::fabs(h) < std::fabs(w) * 0.08f) {
                h = 0; // presque horizontale : on la redresse
            }
            c.x = app->pressPt.x;
            c.y = app->pressPt.y;
            c.w = w;
            c.h = h;
        } else {
            if (GetKeyState(VK_SHIFT) < 0) {
                float s = std::max(std::fabs(w), std::fabs(h));
                w = w < 0 ? -s : s;
                h = h < 0 ? -s : s;
            }
            c.x = std::min(app->pressPt.x, app->pressPt.x + w);
            c.y = std::min(app->pressPt.y, app->pressPt.y + h);
            c.w = std::fabs(w);
            c.h = std::fabs(h);
            if (c.kind == Kind::Text) {
                c.autoWidth = false;
                text::Measure(c);
                c.h = std::max(c.h, std::fabs(h));
            }
        }
        break;
    }
    case Drag::Ink: {
        Pt q = ToPage(app->creating.page, p);
        auto& st = app->creating.strokes.back();
        float ddx = q.x - st.back().x, ddy = q.y - st.back().y;
        if (ddx * ddx + ddy * ddy >= 0.25f) {
            st.push_back(q);
            // Aperçu pendant le tracé : on dessine en coordonnées absolues (boîte 0..1 → page).
        }
        break;
    }
    case Drag::Rubber:
        app->rubber = Rect(std::min(p.x, app->pressDip.x), std::min(p.y, app->pressDip.y), std::max(p.x, app->pressDip.x),
                           std::max(p.y, app->pressDip.y));
        app->selection.clear();
        for (const auto& e : app->doc.elements) {
            auto r = ElementRect(e);
            if (r.right >= app->rubber.left && r.left <= app->rubber.right && r.bottom >= app->rubber.top &&
                r.top <= app->rubber.bottom)
                app->selection.push_back(e.id);
        }
        break;
    case Drag::TextSelect:
        EditMouse(p, true);
        break;
    default:
        break;
    }
    Invalidate();
}

void CanvasUp(D2D1_POINT_2F p) {
    Drag d = app->drag;
    app->drag = Drag::None;
    ReleaseCapture();
    app->guideX = app->guideY = -1;
    switch (d) {
    case Drag::Create: {
        // Un simple clic ne crée rien (il faut double-cliquer) ; un petit tremblement non plus.
        float dx = p.x - app->pressDip.x, dy = p.y - app->pressDip.y;
        if (dx * dx + dy * dy >= 64) {
            Element c = app->creating;
            app->doc.Checkpoint();
            if (c.kind == Kind::Text) {
                c.autoWidth = false;
                c.w = std::max(c.w, c.size * 2);
                text::Measure(c);
                uint32_t id = app->doc.Add(std::move(c)).id;
                BeginEdit(id, true);
            } else if (c.kind == Kind::Mark) {
                float s = std::max(c.w, c.h);
                c.w = c.h = std::max(3.f, s);
                app->doc.Add(std::move(c));
            } else if (c.kind == Kind::Line || (c.w > 1 && c.h > 1)) {
                app->selection = {app->doc.Add(std::move(c)).id};
            }
            MarkChanged();
        }
        break;
    }
    case Drag::Ink:
        app->doc.Checkpoint();
        FinishInk();
        break;
    default:
        break;
    }
    app->dragStart.clear();
    app->handle = -1;
    Invalidate();
}

HCURSOR CursorFor(D2D1_POINT_2F p) {
    static HCURSOR arrow = LoadCursorW(nullptr, IDC_ARROW), hand = LoadCursorW(nullptr, IDC_HAND),
                   cross = LoadCursorW(nullptr, IDC_CROSS), ibeam = LoadCursorW(nullptr, IDC_IBEAM),
                   move = LoadCursorW(nullptr, IDC_SIZEALL), we = LoadCursorW(nullptr, IDC_SIZEWE),
                   ns = LoadCursorW(nullptr, IDC_SIZENS), nwse = LoadCursorW(nullptr, IDC_SIZENWSE),
                   nesw = LoadCursorW(nullptr, IDC_SIZENESW);
    if (app->drag == Drag::Pan || app->spaceDown)
        return hand;
    const Hit* h = HitAt(p);
    if (h && h->action != Action::None && h->action != Action::Backdrop)
        return hand;
    if (Modal() || !app->hasDoc || !Contains(app->canvas, p))
        return arrow;
    if (app->placing)
        return cross;
    if (app->edit.id)
        if (const Element* e = app->doc.Find(app->edit.id); e && Contains(Deflate(ElementRect(*e), -4), p))
            return ibeam;
    if (app->tool != Tool::Pen) {
        int hd = HitHandle(p);
        if (hd >= 0) {
            const Element* e = app->doc.Find(app->selection[0]);
            if (e && e->kind == Kind::Line)
                return cross;
            static const int map[] = {2, 1, 3, 0, 2, 1, 3, 0};
            HCURSOR cs[] = {we, ns, nwse, nesw};
            return cs[map[hd]];
        }
        if (HitElement(p))
            return move;
        if (app->tool == Tool::Select)
            return arrow;
    }
    if (PageAt(p, false) < 0)
        return arrow;
    if (app->tool == Tool::Text) {
        return ibeam;
    }
    return cross;
}

void OnKey(WPARAM key) {
    bool ctrl = GetKeyState(VK_CONTROL) < 0, shift = GetKeyState(VK_SHIFT) < 0, alt = GetKeyState(VK_MENU) < 0;
    // Fenêtres modales et menus
    if (app->overlay == Overlay::Signature) {
        SignatureKey(key);
        Invalidate();
        return;
    }
    if (app->overlay == Overlay::Password) {
        if (key == VK_RETURN)
            SubmitPassword(true);
        else if (key == VK_ESCAPE)
            SubmitPassword(false);
        else
            LineKey(app->pwInput, key);
        Invalidate();
        return;
    }
    if (app->overlay == Overlay::Help) {
        if (key == VK_ESCAPE || key == VK_F1 || key == VK_RETURN)
            app->overlay = Overlay::None;
        Invalidate();
        return;
    }
    if (IsPopup()) {
        PopupKey(key);
        Invalidate();
        return;
    }
    if (app->edit.id) {
        if (EditKey(key)) {
            Invalidate();
            return;
        }
        if (ctrl && (key == 'Z' || key == 'Y')) {
            UndoRedo(key == 'Y' || shift);
            return;
        }
        if (ctrl && key == 'S') {
            Save(shift);
            return;
        }
        if (key == VK_F1) {
            app->overlay = Overlay::Help;
            Invalidate();
        }
        return; // les lettres vont au texte (WM_CHAR)
    }
    if (ctrl) {
        switch (key) {
        case 'O': OpenDialog(); return;
        case 'S': Save(shift); return;
        case 'Z': UndoRedo(shift); return;
        case 'Y': UndoRedo(true); return;
        case 'D': DuplicateSelection(); return;
        case 'C': CopySelection(false); return;
        case 'X': CopySelection(true); return;
        case 'V': Paste(); return;
        case 'B': ApplyStyle(Action::Bold, 0); return;
        case 'I': ApplyStyle(Action::Italic, 0); return;
        case 'U': ApplyStyle(Action::Underline, 0); return;
        case 'A': {
            int page = CurrentPage();
            app->tool = Tool::Select;
            app->selection.clear();
            for (const auto& e : app->doc.elements)
                if (e.page == page)
                    app->selection.push_back(e.id);
            Invalidate();
            return;
        }
        case '0':
        case VK_NUMPAD0: ZoomFit(); Invalidate(); return;
        case VK_OEM_PLUS:
        case VK_ADD: ZoomBy(1.2f); return;
        case VK_OEM_MINUS:
        case VK_SUBTRACT:
        case VK_OEM_6: ZoomBy(1 / 1.2f); return;
        }
        return;
    }
    if (!app->hasDoc) {
        if (key == VK_F1) {
            app->overlay = Overlay::Help;
            Invalidate();
        }
        return;
    }
    switch (key) {
    case VK_DELETE:
    case VK_BACK:
        DeleteSelection();
        return;
    case VK_ESCAPE:
        if (app->placing) {
            app->placing.reset();
            app->tool = Tool::Select;
        } else if (!app->selection.empty()) {
            SelectNone();
        } else {
            app->tool = Tool::Select;
        }
        Invalidate();
        return;
    case VK_RETURN:
        if (app->selection.size() == 1)
            if (const Element* e = app->doc.Find(app->selection[0]); e && e->kind == Kind::Text)
                BeginEdit(e->id, false);
        return;
    case VK_TAB:
        NextField(shift);
        return;
    case VK_LEFT:
    case VK_RIGHT:
    case VK_UP:
    case VK_DOWN: {
        float step = shift ? 10.f : 1.f;
        float dx = key == VK_LEFT ? -step : key == VK_RIGHT ? step : 0;
        float dy = key == VK_UP ? -step : key == VK_DOWN ? step : 0;
        if (!app->selection.empty()) {
            Nudge(dx, dy);
        } else {
            app->scrollX += dx * 6;
            app->scrollY += dy * 6;
            ClampScroll();
            RequestRenders();
            Invalidate();
        }
        return;
    }
    case VK_PRIOR: GoToPage(CurrentPage() - 1); return;
    case VK_NEXT: GoToPage(CurrentPage() + 1); return;
    case VK_HOME: GoToPage(0); return;
    case VK_END: GoToPage(int(app->pages.size()) - 1); return;
    case VK_F1: app->overlay = Overlay::Help; Invalidate(); return;
    case VK_F4: {
        Hit h{};
        h.action = Action::TogglePanel;
        DoAction(h);
        return;
    }
    case VK_OEM_PLUS:
    case VK_ADD:
    case VK_OEM_MINUS:
    case VK_SUBTRACT: {
        bool up = key == VK_OEM_PLUS || key == VK_ADD;
        auto sel = Selected();
        if (sel.empty())
            return;
        Kind k = sel[0]->kind;
        if (k == Kind::Text)
            ApplyStyle(up ? Action::SizeUp : Action::SizeDown, 0);
        else if (k == Kind::Mark)
            ApplyStyle(up ? Action::MarkSizeUp : Action::MarkSizeDown, 0);
        else if (k == Kind::Shape || k == Kind::Line || k == Kind::Ink)
            ApplyStyle(up ? Action::LineWidthUp : Action::LineWidthDown, 0);
        return;
    }
    }
    if (alt || shift)
        return;
    switch (key) {
    case 'V': SetTool(Tool::Select); break;
    case 'T': SetTool(Tool::Text); break;
    case 'D': SetTool(Tool::Date); break;
    case 'X': SetTool(Tool::Mark, int(MarkShape::Cross)); break;
    case 'C': SetTool(Tool::Mark, int(MarkShape::Check)); break;
    case 'O': SetTool(Tool::Mark, int(MarkShape::Disc)); break;
    case 'Q': SetTool(Tool::Mark, int(MarkShape::SquareFill)); break;
    case 'S': SetTool(Tool::Signature); break;
    case 'P': SetTool(Tool::Initials); break;
    case 'F': SetTool(Tool::Pen); break;
    case 'H': SetTool(Tool::Highlight); break;
    case 'B': SetTool(Tool::Whiteout); break;
    case 'R': SetTool(Tool::Rect); break;
    case 'E': SetTool(Tool::Ellipse); break;
    case 'L': SetTool(Tool::Line); break;
    case 'I': SetTool(Tool::Image); break;
    default: return;
    }
    Invalidate();
}

void OnDrop(HDROP drop, D2D1_POINT_2F at) {
    UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
    for (UINT i = 0; i < count; ++i) {
        UINT len = DragQueryFileW(drop, i, nullptr, 0);
        std::wstring path(len + 1, L'\0');
        DragQueryFileW(drop, i, path.data(), len + 1);
        path.resize(len);
        std::wstring lower = path;
        CharLowerBuffW(lower.data(), DWORD(lower.size()));
        bool pdf = lower.size() > 4 && lower.substr(lower.size() - 4) == L".pdf";
        if (pdf) {
            if (ConfirmDiscard())
                OpenPath(path);
            break;
        }
        if (!app->hasDoc)
            continue;
        std::string bytes;
        auto img = ReadFileBytes(path, bytes) ? DecodeImage(std::move(bytes)) : nullptr;
        int page = PageAt(at, false);
        if (!img || page < 0)
            continue;
        Element e;
        e.kind = Kind::Image;
        e.image = img;
        e.w = std::min(180.f, float(img->w) * 0.5f);
        e.h = e.w * img->h / std::max(1, img->w);
        Pt p = ToPage(page, at);
        e.page = page;
        e.x = p.x - e.w / 2;
        e.y = p.y - e.h / 2;
        app->doc.Checkpoint();
        app->selection = {app->doc.Add(std::move(e)).id};
        app->tool = Tool::Select;
        MarkChanged();
    }
    DragFinish(drop);
}

void UpdateHover(D2D1_POINT_2F p) {
    const Hit* h = HitAt(p);
    Action a = h ? h->action : Action::None;
    int idx = h ? h->index : -1;
    std::wstring tip = h ? h->tip : L"";
    if (a != app->hoverAction || idx != app->hoverIndex) {
        app->hoverAction = a;
        app->hoverIndex = idx;
        app->tipVisible = false;
        app->tip = tip;
        app->tipAt = p;
        if (!tip.empty())
            SetTimer(app->hwnd, kTooltipTimer, 550, nullptr);
        else
            KillTimer(app->hwnd, kTooltipTimer);
    }
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE:
        app->hwnd = hwnd;
        return 0;
    case WM_PAINT:
        Paint();
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_SIZE:
        if (app->target)
            app->target->Resize(D2D1::SizeU(LOWORD(lp), HIWORD(lp)));
        ComputeLayout();
        if (app->hasDoc) {
            LayoutPages();
            ClampScroll();
            RequestRenders();
        }
        Invalidate();
        return 0;
    case WM_GETMINMAXINFO: {
        auto* mm = reinterpret_cast<MINMAXINFO*>(lp);
        mm->ptMinTrackSize = {LONG(Px(1040)), LONG(Px(560))};
        return 0;
    }
    case WM_DPICHANGED: {
        app->dpi = float(HIWORD(wp));
        if (app->target)
            app->target->SetDpi(app->dpi, app->dpi);
        auto* r = reinterpret_cast<RECT*>(lp);
        SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        for (auto& p : app->pages)
            p.requestedW = 0;
        RequestRenders();
        Invalidate();
        return 0;
    }
    case WM_SETTINGCHANGE:
    case WM_THEMECHANGED:
        ApplyTheme();
        ApplyDarkTitle();
        Invalidate();
        return 0;
    case WM_NEW_VERSION:
        Invalidate();
        return 0;
    case WM_PAGE_READY:
        OnPageReady();
        return 0;
    case WM_TIMER:
        if (wp == kCaretTimer) {
            app->edit.caretOn = !app->edit.caretOn;
            Invalidate();
        } else if (wp == kTooltipTimer) {
            KillTimer(hwnd, kTooltipTimer);
            app->tipVisible = true;
            Invalidate();
        } else if (wp == kToastTimer) {
            if (GetTickCount64() >= app->toast.until) {
                KillTimer(hwnd, kToastTimer);
                app->toast.text.clear();
            }
            Invalidate();
        }
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT) {
            POINT pt;
            GetCursorPos(&pt);
            ScreenToClient(hwnd, &pt);
            SetCursor(CursorFor({Dip(pt.x), Dip(pt.y)}));
            return TRUE;
        }
        break;
    case WM_MOUSEMOVE: {
        auto p = DipPoint(lp);
        app->mouse = p;
        if (!app->tracking) {
            TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
            TrackMouseEvent(&tme);
            app->tracking = true;
        }
        if (app->drag == Drag::SigPad) {
            SignatureMouse(WM_MOUSEMOVE, p);
        } else if (app->drag != Drag::None) {
            CanvasMove(p);
        } else {
            UpdateHover(p);
            if (app->tipVisible)
                app->tipAt = p;
        }
        app->lastDip = p;
        Invalidate();
        return 0;
    }
    case WM_MOUSELEAVE:
        app->tracking = false;
        app->hoverAction = Action::None;
        app->hoverIndex = -1;
        app->tipVisible = false;
        app->mouse = {-1000, -1000};
        Invalidate();
        return 0;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK: {
        SetFocus(hwnd);
        auto p = DipPoint(lp);
        bool dbl = msg == WM_LBUTTONDBLCLK;
        app->tipVisible = false;
        if (IsPopup()) {
            const Hit* h = HitAt(p);
            if (h && Contains(app->popup.rect, p)) {
                if (h->action != Action::None)
                    DoAction(*h);
            } else {
                ClosePopup();
            }
            return 0;
        }
        if (app->overlay == Overlay::Signature && Contains(app->sig.pad, p) && app->sig.tab == 0) {
            SignatureMouse(WM_LBUTTONDOWN, p);
            return 0;
        }
        if (const Hit* h = HitAt(p)) {
            if (h->action != Action::None) {
                Hit copy = *h;
                if (dbl && copy.action == Action::PanelItem) {
                    DoAction(copy);
                    auto order = PanelOrder();
                    if (copy.index < int(order.size()))
                        if (const Element* e = app->doc.Find(order[size_t(copy.index)]); e && e->kind == Kind::Text)
                            BeginEdit(e->id, false);
                } else {
                    DoAction(copy);
                }
            }
            return 0;
        }
        if (Modal())
            return 0;
        if (app->hasDoc && Contains(app->canvas, p))
            CanvasDown(p, dbl);
        Invalidate();
        return 0;
    }
    case WM_LBUTTONUP: {
        auto p = DipPoint(lp);
        if (app->drag == Drag::SigPad)
            SignatureMouse(WM_LBUTTONUP, p);
        else if (app->drag != Drag::None)
            CanvasUp(p);
        return 0;
    }
    case WM_MBUTTONDOWN:
        if (app->hasDoc) {
            app->drag = Drag::Pan;
            app->lastDip = DipPoint(lp);
            SetCapture(hwnd);
        }
        return 0;
    case WM_MBUTTONUP:
        if (app->drag == Drag::Pan) {
            app->drag = Drag::None;
            ReleaseCapture();
        }
        return 0;
    case WM_CAPTURECHANGED:
        if (app->drag != Drag::None && reinterpret_cast<HWND>(lp) != hwnd) {
            if (app->drag == Drag::Ink || app->drag == Drag::Create)
                app->creating = Element();
            app->drag = Drag::None;
            Invalidate();
        }
        return 0;
    case WM_RBUTTONUP: {
        auto p = DipPoint(lp);
        if (!app->hasDoc || Modal() || !Contains(app->canvas, p))
            return 0;
        if (app->placing) {
            app->placing.reset();
            Invalidate();
            return 0;
        }
        EndEdit();
        uint32_t id = HitElement(p);
        if (id && !IsSelected(id))
            Select(id);
        if (!id)
            SelectNone();
        app->tool = Tool::Select;
        Invalidate();
        POINT sp{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        ClientToScreen(hwnd, &sp);
        ShowContextMenu(sp);
        return 0;
    }
    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL: {
        POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        ScreenToClient(hwnd, &pt);
        D2D1_POINT_2F p{Dip(pt.x), Dip(pt.y)};
        float delta = GET_WHEEL_DELTA_WPARAM(wp) / 120.f;
        if (IsPopup()) {
            PopupWheel(delta);
            return 0;
        }
        if (Modal())
            return 0;
        if (app->hasDoc && app->settings.panel && Contains(app->panelRect, p)) {
            app->panelScroll = std::max(0.f, app->panelScroll - delta * 60);
            Invalidate();
            return 0;
        }
        if (!app->hasDoc)
            return 0;
        bool ctrl = GetKeyState(VK_CONTROL) < 0;
        if (ctrl && msg == WM_MOUSEWHEEL) {
            SetZoom(app->zoom * std::pow(1.12f, delta), p);
            return 0;
        }
        if (msg == WM_MOUSEHWHEEL)
            app->scrollX += delta * 60;
        else if (GetKeyState(VK_SHIFT) < 0)
            app->scrollX -= delta * 60;
        else
            app->scrollY -= delta * 72;
        ClampScroll();
        RequestRenders();
        Invalidate();
        return 0;
    }
    case WM_KEYDOWN:
        if (wp == VK_SPACE && !app->edit.id && app->overlay == Overlay::None && app->hasDoc) {
            app->spaceDown = true;
            SetCursor(LoadCursorW(nullptr, IDC_HAND));
            return 0;
        }
        OnKey(wp);
        return 0;
    case WM_KEYUP:
        if (wp == VK_SPACE)
            app->spaceDown = false;
        return 0;
    case WM_SYSKEYDOWN:
        if (wp == VK_F4)
            break;
        if (wp == VK_MENU)
            return 0;
        break;
    case WM_CHAR: {
        wchar_t ch = wchar_t(wp);
        if (app->overlay == Overlay::Signature)
            SignatureChar(ch);
        else if (app->overlay == Overlay::Password)
            LineChar(app->pwInput, ch);
        else if (app->overlay == Overlay::Fonts)
            PopupChar(ch);
        else if (app->edit.id)
            EditChar(ch);
        Invalidate();
        return 0;
    }
    case WM_DROPFILES: {
        POINT pt;
        DragQueryPoint(reinterpret_cast<HDROP>(wp), &pt);
        OnDrop(reinterpret_cast<HDROP>(wp), {Dip(pt.x), Dip(pt.y)});
        Invalidate();
        return 0;
    }
    case WM_CLOSE:
        if (!ConfirmDiscard())
            return 0;
        SaveWindowPlacement();
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace

void ShowToast(std::wstring text, int kind, std::wstring action, int actionId, int seconds) {
    app->toast.text = std::move(text);
    app->toast.kind = kind;
    app->toast.action = std::move(action);
    app->toast.actionId = actionId;
    app->toast.until = GetTickCount64() + ULONGLONG(seconds) * 1000;
    SetTimer(app->hwnd, kToastTimer, 500, nullptr);
    Invalidate();
}

int Run(const std::wstring& file) {
    App instance;
    app = &instance;
    app->settings = LoadSettings();
    app->settings.text.kind = Kind::Text;
    app->signatures = LoadSignatures();
    CreateResources();
    ApplyTheme();

    HINSTANCE hinst = GetModuleHandleW(nullptr);
    app->appIcon = LoadIconW(hinst, MAKEINTRESOURCEW(1));
    WNDCLASSEXW wc{sizeof(wc)};
    wc.style = CS_DBLCLKS | CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hinst;
    wc.hIcon = app->appIcon;
    wc.hIconSm = app->appIcon;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"EncreWindow";
    RegisterClassExW(&wc);

    RECT r = app->settings.window;
    int x = CW_USEDEFAULT, y = CW_USEDEFAULT, w = 1400, h = 900;
    bool saved = r.right - r.left > 400 && r.bottom - r.top > 300;
    if (saved) {
        x = r.left;
        y = r.top;
        w = r.right - r.left;
        h = r.bottom - r.top;
    } else {
        HMONITOR mon = MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY);
        MONITORINFO mi{sizeof(mi)};
        GetMonitorInfoW(mon, &mi);
        UINT dpiX = 96, dpiY = 96;
        float k = 1.f;
        HDC dc = GetDC(nullptr);
        k = GetDeviceCaps(dc, LOGPIXELSX) / 96.f;
        ReleaseDC(nullptr, dc);
        (void)dpiX;
        (void)dpiY;
        int aw = mi.rcWork.right - mi.rcWork.left, ah = mi.rcWork.bottom - mi.rcWork.top;
        w = std::min(int(1440 * k), aw - 40);
        h = std::min(int(940 * k), ah - 40);
        x = mi.rcWork.left + (aw - w) / 2;
        y = mi.rcWork.top + (ah - h) / 2;
    }
    HWND hwnd = CreateWindowExW(WS_EX_ACCEPTFILES, wc.lpszClassName, L"Encre", WS_OVERLAPPEDWINDOW, x, y, w, h,
                                nullptr, nullptr, hinst, nullptr);
    if (!hwnd)
        return 1;
    app->dpi = float(GetDpiForWindow(hwnd));
    if (saved) {
        WINDOWPLACEMENT wp{sizeof(wp)};
        wp.rcNormalPosition = r;
        wp.showCmd = SW_HIDE;
        SetWindowPlacement(hwnd, &wp);
    }
    ApplyDarkTitle();
    app->view.SetNotify(hwnd, WM_PAGE_READY);
    ShowWindow(hwnd, app->settings.maximized ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL);
    UpdateWindow(hwnd);
    update::Watch(hwnd, WM_NEW_VERSION, kProduct);
    ComputeLayout();
    if (!file.empty())
        OpenPath(file);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    app->view.Close();
    app = nullptr;
    return int(msg.wParam);
}

} // namespace encre::ui
