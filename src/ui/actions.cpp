// Commandes : fichiers, sélection, presse-papiers, styles, placement intelligent.
#include <windows.h>

#include <shellapi.h>
#include <shobjidl.h>

#include <algorithm>
#include <cmath>

#include "core/text.h"
#include "ui/app.h"

namespace encre::ui {
namespace {

std::wstring FileName(const std::wstring& path) {
    size_t s = path.find_last_of(L"\\/");
    return s == std::wstring::npos ? path : path.substr(s + 1);
}
std::wstring Folder(const std::wstring& path) {
    size_t s = path.find_last_of(L"\\/");
    return s == std::wstring::npos ? L"" : path.substr(0, s);
}

void AddRecent(const std::wstring& path) {
    auto& r = app->settings.recent;
    r.erase(std::remove_if(r.begin(), r.end(), [&](const std::wstring& p) { return _wcsicmp(p.c_str(), path.c_str()) == 0; }),
            r.end());
    r.insert(r.begin(), path);
    if (r.size() > 8)
        r.resize(8);
    SaveSettings(app->settings);
}

std::wstring g_pendingPath; // fichier en attente de mot de passe
ULONGLONG g_lastStyleTick = 0;
Action g_lastStyle = Action::None;
ULONGLONG g_lastNudge = 0;

// Un seul instantané d'annulation pour une rafale de clics sur le même réglage.
void StyleCheckpoint(Action a) {
    ULONGLONG now = GetTickCount64();
    if (a != g_lastStyle || now - g_lastStyleTick > 900)
        app->doc.Checkpoint();
    g_lastStyle = a;
    g_lastStyleTick = now;
}

std::vector<Element*> Targets() {
    if (app->edit.id)
        if (Element* e = app->doc.Find(app->edit.id))
            return {e};
    return Selected();
}

void ClampToPage(Element& e) {
    if (e.page < 0 || e.page >= int(app->pages.size()))
        return;
    const auto& s = app->pages[size_t(e.page)].size;
    Box b = Bounds(e);
    float dx = 0, dy = 0;
    if (b.r > s.w)
        dx = s.w - b.r;
    if (b.l + dx < 0)
        dx = -b.l;
    if (b.b > s.h)
        dy = s.h - b.b;
    if (b.t + dy < 0)
        dy = -b.t;
    e.x += dx;
    e.y += dy;
}

std::shared_ptr<ImageData> ClipboardImage() {
    std::shared_ptr<ImageData> img;
    if (!IsClipboardFormatAvailable(CF_DIB) || !OpenClipboard(app->hwnd))
        return img;
    if (HANDLE h = GetClipboardData(CF_DIB)) {
        size_t size = GlobalSize(h);
        if (auto* p = static_cast<const uint8_t*>(GlobalLock(h))) {
            // Fichier BMP = en-tête de fichier + DIB.
            const auto* bih = reinterpret_cast<const BITMAPINFOHEADER*>(p);
            DWORD offBits = sizeof(BITMAPFILEHEADER) + bih->biSize + (bih->biCompression == BI_BITFIELDS ? 12 : 0) +
                            bih->biClrUsed * 4;
            if (bih->biBitCount <= 8 && bih->biClrUsed == 0)
                offBits += (1u << bih->biBitCount) * 4;
            BITMAPFILEHEADER fh{};
            fh.bfType = 0x4D42;
            fh.bfSize = DWORD(sizeof(fh) + size);
            fh.bfOffBits = offBits;
            std::string bmp(reinterpret_cast<const char*>(&fh), sizeof(fh));
            bmp.append(reinterpret_cast<const char*>(p), size);
            GlobalUnlock(h);
            CloseClipboard();
            img = DecodeImage(std::move(bmp));
            if (img) {
                // Les captures d'écran collées ont souvent un alpha nul : on les rend opaques.
                bool allZero = true;
                for (size_t i = 3; i < img->bgra.size(); i += 4)
                    if (img->bgra[i]) {
                        allZero = false;
                        break;
                    }
                if (allZero)
                    for (size_t i = 3; i < img->bgra.size(); i += 4)
                        img->bgra[i] = 255;
                img->alpha = !allZero && img->alpha;
                img->jpeg = false;
                img->encoded = EncodePng(img->w, img->h, img->bgra);
            }
            return img;
        }
    }
    CloseClipboard();
    return img;
}

} // namespace

std::wstring Today() {
    wchar_t buf[64]{};
    GetDateFormatEx(L"fr-FR", 0, nullptr, L"dd/MM/yyyy", buf, 64, nullptr);
    return buf;
}

void UpdateTitle() {
    std::wstring title = L"Encre";
    if (app->hasDoc) {
        title = FileName(app->path) + (app->doc.Version() != app->savedVersion ? L" •" : L"") + L" — Encre";
    }
    SetWindowTextW(app->hwnd, title.c_str());
}

void MarkChanged() {
    app->doc.Touch();
    UpdateTitle();
    Invalidate();
}

void Changed() {
    MarkChanged();
}

// ---------------------------------------------------------------------------------------------
// Fichiers

void OpenDialog() {
    if (!ConfirmDiscard())
        return;
    ComPtr<IFileOpenDialog> dlg;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg))))
        return;
    COMDLG_FILTERSPEC types[] = {{L"Documents PDF", L"*.pdf"}};
    dlg->SetFileTypes(1, types);
    dlg->SetTitle(L"Ouvrir un PDF à remplir");
    if (FAILED(dlg->Show(app->hwnd)))
        return;
    ComPtr<IShellItem> item;
    PWSTR path = nullptr;
    if (FAILED(dlg->GetResult(&item)) || FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)))
        return;
    std::wstring p = path;
    CoTaskMemFree(path);
    OpenPath(p);
}

bool OpenPath(const std::wstring& path, const std::wstring& password) {
    std::string bytes;
    if (!ReadFileBytes(path, bytes)) {
        ShowToast(L"Impossible de lire « " + FileName(path) + L" ».", 2);
        return false;
    }
    std::string base;
    std::vector<Element> restored;
    bool embedded = ReadEmbedded(bytes, base, restored);
    if (!embedded)
        base = std::move(bytes);
    SetCursor(LoadCursorW(nullptr, IDC_WAIT));
    std::wstring err;
    bool needPw = false;
    if (!app->view.Open(base, password, err, needPw)) {
        if (needPw) {
            g_pendingPath = path;
            app->pwInput = LineInput();
            app->pwInput.password = true;
            app->overlay = Overlay::Password;
            if (!password.empty())
                ShowToast(err, 2);
            Invalidate();
            return false;
        }
        ShowToast(err.empty() ? L"Ce fichier n'a pas pu être ouvert." : err, 2, {}, 0, 8);
        return false;
    }
    EndEdit();
    app->hasDoc = true;
    app->path = path;
    app->outPath = embedded ? path : L"";
    app->password = password;
    app->base = std::move(base);
    app->doc = Document();
    for (auto& e : restored) {
        e.id = 0;
        if (e.kind == Kind::Text)
            text::Measure(e);
        app->doc.Add(std::move(e));
    }
    app->doc.ClearHistory();
    app->savedVersion = app->doc.Version();
    app->selection.clear();
    app->placing.reset();
    app->layouts.clear();
    app->images.clear();
    app->pages.clear();
    for (const auto& s : app->view.Sizes()) {
        PageView pv;
        pv.size = s;
        app->pages.push_back(std::move(pv));
    }
    app->fields = ReadFormFields(app->base, app->view.Sizes());
    app->scrollX = app->scrollY = 0;
    app->panelScroll = 0;
    app->tool = Tool::Select;
    ZoomFit();
    app->scrollY = 0;
    ClampScroll();
    RequestRenders();
    AddRecent(path);
    UpdateTitle();
    if (embedded)
        ShowToast(L"Document rempli avec Encre : vos ajouts sont de nouveau modifiables.", 1, {}, 0, 7);
    else if (app->view.Sizes().size() > 0 && !app->fields.empty())
        ShowToast(L"Formulaire détecté : « Préparer les champs » à droite, puis Tab pour aller d'un champ à l'autre.",
                  0, {}, 0, 8);
    Invalidate();
    return true;
}

void SubmitPassword(bool ok) {
    app->overlay = Overlay::None;
    if (ok && !g_pendingPath.empty())
        OpenPath(g_pendingPath, app->pwInput.text);
    Invalidate();
}

bool ConfirmDiscard() {
    if (!app->hasDoc || app->doc.Version() == app->savedVersion)
        return true;
    std::wstring msg = L"Enregistrer les modifications apportées à « " + FileName(app->path) + L" » ?";
    int r = MessageBoxW(app->hwnd, msg.c_str(), L"Encre", MB_YESNOCANCEL | MB_ICONQUESTION);
    if (r == IDCANCEL)
        return false;
    if (r == IDYES)
        return Save(false);
    return true;
}

bool Save(bool saveAs) {
    if (!app->hasDoc)
        return false;
    EndEdit();
    std::wstring out = app->outPath;
    if (out.empty() || saveAs) {
        ComPtr<IFileSaveDialog> dlg;
        if (FAILED(CoCreateInstance(CLSID_FileSaveDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg))))
            return false;
        COMDLG_FILTERSPEC types[] = {{L"Document PDF", L"*.pdf"}};
        dlg->SetFileTypes(1, types);
        dlg->SetDefaultExtension(L"pdf");
        dlg->SetTitle(L"Enregistrer le PDF rempli");
        std::wstring name = FileName(app->path);
        if (name.size() > 4 && _wcsicmp(name.c_str() + name.size() - 4, L".pdf") == 0)
            name.resize(name.size() - 4);
        if (name.find(L" - rempli") == std::wstring::npos)
            name += L" - rempli";
        dlg->SetFileName((name + L".pdf").c_str());
        ComPtr<IShellItem> folder;
        if (SUCCEEDED(SHCreateItemFromParsingName(Folder(app->path).c_str(), nullptr, IID_PPV_ARGS(&folder))))
            dlg->SetFolder(folder.Get());
        if (FAILED(dlg->Show(app->hwnd)))
            return false;
        ComPtr<IShellItem> item;
        PWSTR path = nullptr;
        if (FAILED(dlg->GetResult(&item)) || FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)))
            return false;
        out = path;
        CoTaskMemFree(path);
    }
    SetCursor(LoadCursorW(nullptr, IDC_WAIT));
    std::vector<Element> elements;
    for (const auto& e : app->doc.elements)
        if (!(e.kind == Kind::Text && e.text.empty()) || e.role == "field")
            elements.push_back(e);
    RasterFn raster = [](int page, int width, std::string& jpeg, int& w, int& h) {
        return app->view.RenderJpeg(page, width, jpeg, w, h);
    };
    auto res = Export(app->base, elements, app->view.Sizes(), raster);
    if (!res.ok) {
        ShowToast(res.error.empty() ? L"L'enregistrement a échoué." : res.error, 2, {}, 0, 8);
        return false;
    }
    if (!WriteFileAtomic(out, res.bytes)) {
        ShowToast(L"Impossible d'écrire « " + FileName(out) + L" » (fichier ouvert ailleurs ?).", 2, {}, 0, 8);
        return false;
    }
    app->outPath = res.rasterized ? L"" : out;
    app->path = out;
    app->savedVersion = app->doc.Version();
    AddRecent(out);
    UpdateTitle();
    if (res.rasterized)
        ShowToast(L"PDF protégé : enregistré en version image (le contenu d'origine ne pouvait pas être modifié).", 0,
                  L"Ouvrir", kToastOpenFile, 9);
    else
        ShowToast(L"Enregistré : " + FileName(out), 1, L"Ouvrir", kToastOpenFile, 7);
    Invalidate();
    return true;
}

// ---------------------------------------------------------------------------------------------
// Outils et sélection

Element Proto(Tool t) {
    Element e;
    const auto& s = app->settings;
    switch (t) {
    case Tool::Text:
    case Tool::Date:
        e = s.text;
        e.kind = Kind::Text;
        e.text.clear();
        e.role.clear();
        e.autoWidth = true;
        break;
    case Tool::Mark:
        e.kind = Kind::Mark;
        e.mark = s.mark;
        e.color = s.markColor;
        e.w = e.h = s.markSize;
        break;
    case Tool::Highlight:
        e.kind = Kind::Shape;
        e.filled = true;
        e.stroked = false;
        e.fill = 0xFFE14D;
        e.color = 0xFFE14D;
        e.opacity = 0.45f;
        e.multiply = true;
        break;
    case Tool::Whiteout:
        e.kind = Kind::Shape;
        e.filled = true;
        e.stroked = false;
        e.fill = 0xFFFFFF;
        e.color = 0xFFFFFF;
        break;
    case Tool::Rect:
    case Tool::Ellipse:
        e.kind = Kind::Shape;
        e.shape = t == Tool::Ellipse ? ShapeKind::Ellipse : ShapeKind::Rect;
        e.color = s.shapeColor;
        e.lineWidth = s.lineWidth;
        e.filled = false;
        break;
    case Tool::Line:
        e.kind = Kind::Line;
        e.color = s.shapeColor;
        e.lineWidth = s.lineWidth;
        break;
    case Tool::Pen:
        e.kind = Kind::Ink;
        e.color = s.penColor;
        break;
    default:
        e.kind = Kind::Shape;
        break;
    }
    return e;
}

void SetTool(Tool t, int mark) {
    if (!app->hasDoc && t != Tool::Select)
        return;
    EndEdit();
    app->placing.reset();
    if (mark >= 0) {
        app->settings.mark = MarkShape(mark);
        if (!app->selection.empty()) {
            auto sel = Selected();
            if (std::all_of(sel.begin(), sel.end(), [](Element* e) { return e->kind == Kind::Mark; })) {
                ApplyStyle(Action::MarkShape, mark); // changer la forme des marques sélectionnées
                return;
            }
        }
    }
    app->tool = t;
    if (t != Tool::Select)
        app->selection.clear();
    if (t == Tool::Signature || t == Tool::Initials)
        OpenSignature(t == Tool::Initials);
    else if (t == Tool::Image)
        InsertImage();
    Invalidate();
}

bool IsSelected(uint32_t id) {
    return std::find(app->selection.begin(), app->selection.end(), id) != app->selection.end();
}

void Select(uint32_t id, bool add) {
    if (app->edit.id && app->edit.id != id)
        EndEdit();
    if (!add)
        app->selection.clear();
    if (id && !IsSelected(id))
        app->selection.push_back(id);
    else if (id && add)
        app->selection.erase(std::remove(app->selection.begin(), app->selection.end(), id), app->selection.end());
    Invalidate();
}

void SelectNone() {
    EndEdit();
    app->selection.clear();
    Invalidate();
}

std::vector<Element*> Selected() {
    std::vector<Element*> out;
    for (uint32_t id : app->selection)
        if (Element* e = app->doc.Find(id))
            out.push_back(e);
    return out;
}

void DeleteSelection() {
    if (app->selection.empty())
        return;
    EndEdit();
    app->doc.Checkpoint();
    for (uint32_t id : app->selection) {
        app->doc.Remove(id);
        app->layouts.erase(id);
    }
    app->selection.clear();
    MarkChanged();
}

void DuplicateSelection(float dx, float dy) {
    auto sel = Selected();
    if (sel.empty())
        return;
    EndEdit();
    app->doc.Checkpoint();
    std::vector<Element> copies;
    for (Element* e : sel) {
        Element c = *e;
        c.id = 0;
        c.x += dx;
        c.y += dy;
        ClampToPage(c);
        copies.push_back(c);
    }
    app->selection.clear();
    for (auto& c : copies)
        app->selection.push_back(app->doc.Add(std::move(c)).id);
    MarkChanged();
}

void CopyToAllPages() {
    auto sel = Selected();
    if (sel.empty() || app->pages.size() < 2)
        return;
    EndEdit();
    std::vector<Element> src;
    for (Element* e : sel)
        src.push_back(*e);
    app->doc.Checkpoint();
    int added = 0;
    for (const auto& e : src) {
        const auto& from = app->pages[size_t(e.page)].size;
        for (int p = 0; p < int(app->pages.size()); ++p) {
            if (p == e.page)
                continue;
            const auto& to = app->pages[size_t(p)].size;
            Element c = e;
            c.id = 0;
            c.page = p;
            // Même position relative si les pages n'ont pas la même taille.
            if (std::fabs(from.w - to.w) > 1 || std::fabs(from.h - to.h) > 1) {
                c.x = e.x / from.w * to.w;
                c.y = e.y / from.h * to.h;
            }
            ClampToPage(c);
            bool exists = std::any_of(app->doc.elements.begin(), app->doc.elements.end(), [&](const Element& o) {
                return o.page == p && o.kind == c.kind && std::fabs(o.x - c.x) < 1 && std::fabs(o.y - c.y) < 1;
            });
            if (exists)
                continue;
            app->doc.Add(std::move(c));
            ++added;
        }
    }
    MarkChanged();
    ShowToast(added ? L"Copié sur " + std::to_wstring(app->pages.size() - 1) + L" autres pages." : L"Déjà présent sur toutes les pages.",
              1, L"Annuler", kToastUndo);
}

void CopySelection(bool cut) {
    auto sel = Selected();
    if (sel.empty())
        return;
    app->clipboard.clear();
    std::wstring text;
    for (Element* e : sel) {
        app->clipboard.push_back(*e);
        if (e->kind == Kind::Text && !e->text.empty())
            text += (text.empty() ? L"" : L"\n") + e->text;
    }
    SetClipboardText(text.empty() ? L" " : text);
    app->clipboardSeq = GetClipboardSequenceNumber();
    if (cut)
        DeleteSelection();
}

void Paste() {
    if (!app->hasDoc)
        return;
    if (app->edit.id) {
        EditPaste(ClipboardText());
        return;
    }
    int page = CurrentPage();
    auto c = app->canvas;
    D2D1_POINT_2F center{(c.left + c.right) / 2, (c.top + c.bottom) / 2};
    Pt at = ToPage(page, center);
    if (GetClipboardSequenceNumber() == app->clipboardSeq && !app->clipboard.empty()) {
        app->doc.Checkpoint();
        app->selection.clear();
        bool samePage = std::all_of(app->clipboard.begin(), app->clipboard.end(),
                                    [&](const Element& e) { return e.page == page; });
        for (const auto& src : app->clipboard) {
            Element e = src;
            e.id = 0;
            if (samePage) {
                e.x += 10;
                e.y += 10;
            }
            e.page = page;
            ClampToPage(e);
            app->selection.push_back(app->doc.Add(std::move(e)).id);
        }
        // Collages successifs : chaque copie se décale un peu plus.
        for (auto& e : app->clipboard)
            if (samePage) {
                e.x += 10;
                e.y += 10;
            }
        MarkChanged();
        return;
    }
    if (auto img = ClipboardImage()) {
        Element e;
        e.kind = Kind::Image;
        e.image = img;
        float maxW = 200.f;
        e.w = std::min(maxW, float(img->w) * 0.75f);
        e.h = e.w * img->h / std::max(1, img->w);
        StartPlacing(e);
        return;
    }
    std::wstring s = ClipboardText();
    if (s.empty())
        return;
    Element e = Proto(Tool::Text);
    e.page = page;
    e.text = s;
    text::Measure(e);
    e.x = at.x - e.w / 2;
    e.y = at.y - e.h / 2;
    ClampToPage(e);
    app->doc.Checkpoint();
    app->selection = {app->doc.Add(std::move(e)).id};
    MarkChanged();
}

void Nudge(float dx, float dy) {
    auto sel = Selected();
    if (sel.empty())
        return;
    ULONGLONG now = GetTickCount64();
    if (now - g_lastNudge > 1000)
        app->doc.Checkpoint();
    g_lastNudge = now;
    for (Element* e : Selected()) {
        e->x += dx;
        e->y += dy;
        ClampToPage(*e);
    }
    MarkChanged();
}

void UndoRedo(bool redo) {
    if (app->edit.id) {
        app->edit = TextEdit();
        KillTimer(app->hwnd, kCaretTimer);
    }
    if (redo ? app->doc.Redo() : app->doc.Undo()) {
        app->selection.erase(std::remove_if(app->selection.begin(), app->selection.end(),
                                            [](uint32_t id) { return !app->doc.Find(id); }),
                             app->selection.end());
        for (auto& e : app->doc.elements)
            if (e.kind == Kind::Text)
                text::Measure(e);
        MarkChanged();
    }
}

void BringToFront(bool front) {
    if (app->selection.empty())
        return;
    app->doc.Checkpoint();
    auto& v = app->doc.elements;
    std::stable_partition(v.begin(), v.end(), [&](const Element& e) { return front != IsSelected(e.id); });
    MarkChanged();
}

// ---------------------------------------------------------------------------------------------
// Styles

void ApplyStyle(Action a, int index) {
    auto targets = Targets();
    Element shown = targets.empty() ? Proto(app->tool) : *targets[0];
    auto& s = app->settings;
    if (!targets.empty())
        StyleCheckpoint(a);
    auto eachText = [&](auto fn) {
        for (Element* e : targets)
            if (e->kind == Kind::Text) {
                fn(*e);
                text::Measure(*e);
            }
        fn(s.text);
    };
    auto stepSize = [](float v, bool up) {
        const float sizes[] = {6, 7, 8, 9, 10, 10.5f, 11, 12, 13, 14, 16, 18, 20, 22, 24, 28, 32, 36, 42, 48, 60, 72};
        if (up) {
            for (float x : sizes)
                if (x > v + 0.01f)
                    return x;
            return std::min(200.f, v + 12);
        }
        for (int i = int(std::size(sizes)) - 1; i >= 0; --i)
            if (sizes[i] < v - 0.01f)
                return sizes[i];
        return std::max(4.f, v - 1);
    };
    switch (a) {
    case Action::FontPicker: {
        std::wstring font = s.text.font;
        eachText([&](Element& e) { e.font = font; });
        break;
    }
    case Action::SizeDown:
    case Action::SizeUp: {
        bool up = a == Action::SizeUp;
        for (Element* e : targets)
            if (e->kind == Kind::Text) {
                e->size = stepSize(e->size, up);
                text::Measure(*e);
            }
        s.text.size = stepSize(shown.kind == Kind::Text ? shown.size : s.text.size, up);
        break;
    }
    case Action::SizePicker: {
        float v = index / 100.f;
        eachText([&](Element& e) { e.size = v; });
        break;
    }
    case Action::Bold: {
        bool v = !shown.bold;
        eachText([&](Element& e) { e.bold = v; });
        break;
    }
    case Action::Italic: {
        bool v = !shown.italic;
        eachText([&](Element& e) { e.italic = v; });
        break;
    }
    case Action::Underline: {
        bool v = !shown.underline;
        eachText([&](Element& e) { e.underline = v; });
        break;
    }
    case Action::Strike: {
        bool v = !shown.strike;
        eachText([&](Element& e) { e.strike = v; });
        break;
    }
    case Action::Align:
        eachText([&](Element& e) { e.align = index; });
        break;
    case Action::SpacingDown:
    case Action::SpacingUp: {
        float v = std::clamp(shown.spacing + (a == Action::SpacingUp ? 0.5f : -0.5f), -2.f, 40.f);
        eachText([&](Element& e) { e.spacing = v; });
        break;
    }
    case Action::LeadingDown:
    case Action::LeadingUp: {
        float v = std::clamp(std::round((shown.leading + (a == Action::LeadingUp ? 0.1f : -0.1f)) * 10) / 10, 0.6f, 3.f);
        eachText([&](Element& e) { e.leading = v; });
        break;
    }
    case Action::FillToggle: {
        bool v = !shown.hasFill;
        eachText([&](Element& e) { e.hasFill = v; });
        break;
    }
    case Action::MarkShape:
        for (Element* e : targets)
            if (e->kind == Kind::Mark)
                e->mark = MarkShape(index);
        s.mark = MarkShape(index);
        break;
    case Action::MarkSizeDown:
    case Action::MarkSizeUp: {
        float d = a == Action::MarkSizeUp ? 1.f : -1.f;
        for (Element* e : targets)
            if (e->kind == Kind::Mark) {
                float cx = e->x + e->w / 2, cy = e->y + e->h / 2;
                float k = std::clamp(std::min(e->w, e->h) + d, 3.f, 120.f) / std::max(0.1f, std::min(e->w, e->h));
                e->w *= k;
                e->h *= k;
                e->x = cx - e->w / 2;
                e->y = cy - e->h / 2;
            }
        s.markSize = std::clamp((targets.empty() ? s.markSize : std::min(shown.w, shown.h)) + d, 3.f, 120.f);
        break;
    }
    case Action::LineWidthDown:
    case Action::LineWidthUp: {
        bool up = a == Action::LineWidthUp;
        for (Element* e : targets) {
            if (e->kind == Kind::Ink) {
                float w = std::clamp(e->inkWidth * e->h + (up ? 0.3f : -0.3f), 0.3f, 12.f);
                e->inkWidth = w / std::max(1.f, e->h);
            } else if (e->kind == Kind::Shape || e->kind == Kind::Line) {
                e->lineWidth = std::clamp(e->lineWidth + (up ? 0.5f : -0.5f), 0.25f, 20.f);
                if (e->kind == Kind::Shape)
                    e->stroked = true;
            }
        }
        if (app->tool == Tool::Pen && targets.empty())
            s.penWidth = std::clamp(s.penWidth + (up ? 0.3f : -0.3f), 0.3f, 12.f);
        else if (targets.empty() || shown.kind != Kind::Ink)
            s.lineWidth = std::clamp((targets.empty() ? s.lineWidth : shown.lineWidth) + (up ? 0.5f : -0.5f), 0.25f, 20.f);
        break;
    }
    case Action::OpacityDown:
    case Action::OpacityUp: {
        float v = std::clamp(std::round((shown.opacity + (a == Action::OpacityUp ? 0.1f : -0.1f)) * 10) / 10, 0.1f, 1.f);
        for (Element* e : targets)
            e->opacity = v;
        break;
    }
    default:
        break;
    }
    SaveSettings(s);
    MarkChanged();
}

void SetColor(int target, uint32_t color) {
    auto targets = Targets();
    bool none = color == 0xFF000000u;
    if (!targets.empty())
        app->doc.Checkpoint();
    auto& s = app->settings;
    for (Element* e : targets) {
        if (target == 0) {
            if (e->kind == Kind::Shape) {
                e->stroked = !none;
                if (!none)
                    e->color = color;
            } else if (!none) {
                e->color = color;
            }
        } else {
            if (e->kind == Kind::Text) {
                e->hasFill = !none;
                if (!none)
                    e->fill = color;
            } else if (e->kind == Kind::Shape) {
                e->filled = !none;
                if (!none)
                    e->fill = color;
            }
        }
    }
    if (!none && target == 0) {
        Kind k = targets.empty() ? Proto(app->tool).kind : targets[0]->kind;
        if (k == Kind::Text)
            s.text.color = color;
        else if (k == Kind::Mark)
            s.markColor = color;
        else if (k == Kind::Ink && (targets.empty() || targets[0]->role.empty()))
            s.penColor = color;
        else if (k == Kind::Shape || k == Kind::Line)
            if (app->tool != Tool::Highlight && app->tool != Tool::Whiteout)
                s.shapeColor = color;
    }
    if (target == 1 && targets.empty()) {
        s.text.hasFill = !none;
        if (!none)
            s.text.fill = color;
    }
    SaveSettings(s);
    MarkChanged();
}

// ---------------------------------------------------------------------------------------------
// Placement

Element NewText(int page, Pt p) {
    Element e = Proto(Tool::Text);
    e.page = page;
    text::Measure(e);
    bool snap = app->settings.snap && GetKeyState(VK_MENU) >= 0;
    Box box{};
    float lineY = 0;
    if (snap && DetectBox(page, p, box, 70) && box.b - box.t >= 6 && box.b - box.t <= 60 &&
        box.r - box.l >= (box.b - box.t) * 1.2f) {
        float bh = box.b - box.t;
        if (e.h > bh * 0.95f) {
            e.size = std::max(5.f, e.size * bh * 0.85f / e.h);
            text::Measure(e);
        }
        e.x = std::max(box.l + 2.5f, std::min(p.x, box.r - e.w - 2));
        if (p.x - box.l < 30)
            e.x = box.l + 2.5f;
        e.y = box.t + (bh - e.h) / 2;
    } else if (snap && DetectLine(page, p, lineY)) {
        e.x = p.x;
        e.y = lineY - 1.5f - text::FirstBaseline(e);
    } else {
        e.x = p.x;
        e.y = p.y - e.h / 2;
    }
    ClampToPage(e);
    return e;
}

void PlaceAt(Tool t, int page, Pt p, bool snapAllowed) {
    bool snap = snapAllowed && app->settings.snap && GetKeyState(VK_MENU) >= 0;
    switch (t) {
    case Tool::Text: {
        if (const FormField* f = snap ? FieldAt(page, p) : nullptr; f && !f->checkbox) {
            for (auto& e : app->doc.elements)
                if (e.page == page && e.kind == Kind::Text && std::fabs(e.x - f->x) < f->w && e.y >= f->y - 2 &&
                    e.y <= f->y + f->h) {
                    D2D1_POINT_2F at = ToScreen(page, p);
                    BeginEdit(e.id, false, &at);
                    return;
                }
        }
        app->doc.Checkpoint();
        Element e = NewText(page, p);
        if (const FormField* f = snap ? FieldAt(page, p) : nullptr; f && !f->checkbox) {
            e.autoWidth = false;
            e.x = f->x + 2;
            e.w = f->w - 4;
            text::Measure(e);
            e.y = f->y + std::max(0.f, (f->h - e.h) / 2);
        }
        uint32_t id = app->doc.Add(std::move(e)).id;
        BeginEdit(id, true);
        MarkChanged();
        break;
    }
    case Tool::Date: {
        app->doc.Checkpoint();
        Element e = NewText(page, p);
        e.text = Today();
        text::Measure(e);
        ClampToPage(e);
        app->selection = {app->doc.Add(std::move(e)).id};
        MarkChanged();
        break;
    }
    case Tool::Mark: {
        // Recliquer sur une marque l'enlève : on coche et décoche comme sur papier.
        uint32_t hit = HitElement(ToScreen(page, p));
        if (const Element* h = app->doc.Find(hit); h && h->kind == Kind::Mark) {
            app->doc.Checkpoint();
            app->doc.Remove(hit);
            app->selection.clear();
            MarkChanged();
            break;
        }
        Element e = Proto(Tool::Mark);
        e.page = page;
        float s = app->settings.markSize;
        Box box{};
        const FormField* f = snap ? FieldAt(page, p) : nullptr;
        if (f && f->checkbox && f->w < 40 && f->h < 40) {
            e.x = f->x;
            e.y = f->y;
            e.w = f->w;
            e.h = f->h;
        } else if (snap && DetectBox(page, p, box, 36) && box.r - box.l >= 3.5f && box.b - box.t >= 3.5f &&
                   box.r - box.l <= 36 && box.b - box.t <= 36 &&
                   (box.r - box.l) / (box.b - box.t) < 2.2f && (box.b - box.t) / (box.r - box.l) < 2.2f) {
            float side = std::min(box.r - box.l, box.b - box.t) * 1.18f;
            e.w = e.h = side;
            e.x = (box.l + box.r) / 2 - side / 2;
            e.y = (box.t + box.b) / 2 - side / 2;
        } else {
            e.w = e.h = s;
            e.x = p.x - s / 2;
            e.y = p.y - s / 2;
        }
        ClampToPage(e);
        app->doc.Checkpoint();
        app->doc.Add(std::move(e));
        app->selection.clear();
        MarkChanged();
        break;
    }
    case Tool::Highlight:
    case Tool::Whiteout:
    case Tool::Rect:
    case Tool::Ellipse: {
        Element e = Proto(t);
        e.page = page;
        e.w = t == Tool::Ellipse ? 70.f : 110.f;
        e.h = t == Tool::Ellipse ? 24.f : 16.f;
        e.x = p.x - e.w / 2;
        e.y = p.y - e.h / 2;
        ClampToPage(e);
        app->doc.Checkpoint();
        app->selection = {app->doc.Add(std::move(e)).id};
        MarkChanged();
        break;
    }
    case Tool::Line: {
        Element e = Proto(t);
        e.page = page;
        e.x = p.x;
        e.y = p.y;
        e.w = 90;
        e.h = 0;
        ClampToPage(e);
        app->doc.Checkpoint();
        app->selection = {app->doc.Add(std::move(e)).id};
        MarkChanged();
        break;
    }
    default:
        break;
    }
}

void InsertImage() {
    ComPtr<IFileOpenDialog> dlg;
    app->tool = Tool::Select;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg))))
        return;
    COMDLG_FILTERSPEC types[] = {{L"Images", L"*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.tif;*.tiff;*.webp"}};
    dlg->SetFileTypes(1, types);
    dlg->SetTitle(L"Image, tampon ou logo à poser");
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
    Element e;
    e.kind = Kind::Image;
    e.image = img;
    e.w = std::min(180.f, float(img->w) * 0.5f);
    e.h = e.w * img->h / std::max(1, img->w);
    app->tool = Tool::Image;
    StartPlacing(e);
}

void PrepareFields() {
    if (app->fields.empty())
        return;
    EndEdit();
    app->doc.Checkpoint();
    int count = 0;
    for (const auto& f : app->fields) {
        if (f.checkbox)
            continue;
        Element e = Proto(Tool::Text);
        e.role = "field";
        e.page = f.page;
        e.autoWidth = false;
        e.hasFill = false;
        if (f.comb && f.maxLen > 0) {
            float cell = f.w / f.maxLen;
            e.font = L"Courier New";
            e.size = std::clamp(std::min(f.h * 0.7f, cell * 1.4f), 6.f, 18.f);
            float advance = e.size * 0.6f;
            e.spacing = std::max(0.f, cell - advance);
            e.x = f.x + std::max(0.f, (cell - advance) / 2);
            e.w = f.w + cell;
        } else {
            if (!f.multiline)
                e.size = std::clamp(std::min(e.size, f.h * 0.68f), 6.f, 14.f);
            e.x = f.x + 2;
            e.w = std::max(10.f, f.w - 4);
        }
        text::Measure(e);
        e.y = f.multiline ? f.y + 2 : f.y + std::max(0.f, (f.h - e.h) / 2);
        app->doc.Add(std::move(e));
        ++count;
    }
    MarkChanged();
    ShowToast(std::to_wstring(count) + L" champs prêts : tapez, puis Tab pour passer au suivant.", 1);
    app->selection.clear();
    NextField(false);
}

void NextField(bool back) {
    std::vector<uint32_t> order;
    for (uint32_t id : PanelOrder())
        if (const Element* e = app->doc.Find(id); e && e->kind == Kind::Text)
            order.push_back(id);
    if (order.empty())
        return;
    uint32_t cur = app->edit.id ? app->edit.id : app->selection.empty() ? 0 : app->selection[0];
    auto it = std::find(order.begin(), order.end(), cur);
    int i;
    if (it == order.end())
        i = back ? int(order.size()) - 1 : 0;
    else
        i = (int(it - order.begin()) + (back ? -1 : 1) + int(order.size())) % int(order.size());
    uint32_t next = order[size_t(i)];
    EndEdit();
    if (const Element* e = app->doc.Find(next)) {
        BeginEdit(next, false);
        app->edit.anchor = 0; // tout sélectionner : retaper remplace
        ScrollToElement(*e);
    }
}

void ShowContextMenu(POINT screen) {
    enum { kEdit = 1, kDup, kCopy, kCut, kPaste, kAll, kFront, kBack, kDelete, kSelectAll, kSigAll };
    HMENU m = CreatePopupMenu();
    auto sel = Selected();
    if (!sel.empty()) {
        if (sel.size() == 1 && sel[0]->kind == Kind::Text)
            AppendMenuW(m, MF_STRING, kEdit, L"Modifier le texte\tEntrée");
        AppendMenuW(m, MF_STRING, kDup, L"Dupliquer\tCtrl+D");
        AppendMenuW(m, MF_STRING, kCopy, L"Copier\tCtrl+C");
        AppendMenuW(m, MF_STRING, kCut, L"Couper\tCtrl+X");
        AppendMenuW(m, MF_STRING, kPaste, L"Coller\tCtrl+V");
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING | (app->pages.size() > 1 ? 0 : MF_GRAYED), kAll, L"Copier sur toutes les pages");
        AppendMenuW(m, MF_STRING, kFront, L"Premier plan");
        AppendMenuW(m, MF_STRING, kBack, L"Arrière-plan");
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING, kDelete, L"Supprimer\tSuppr");
    } else {
        AppendMenuW(m, MF_STRING, kPaste, L"Coller\tCtrl+V");
        AppendMenuW(m, MF_STRING, kSelectAll, L"Tout sélectionner sur la page\tCtrl+A");
    }
    int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, screen.x, screen.y, 0, app->hwnd, nullptr);
    DestroyMenu(m);
    switch (cmd) {
    case kEdit:
        BeginEdit(sel[0]->id, false);
        break;
    case kDup: DuplicateSelection(); break;
    case kCopy: CopySelection(false); break;
    case kCut: CopySelection(true); break;
    case kPaste: Paste(); break;
    case kAll: CopyToAllPages(); break;
    case kFront: BringToFront(true); break;
    case kBack: BringToFront(false); break;
    case kDelete: DeleteSelection(); break;
    case kSelectAll: {
        int page = CurrentPage();
        app->selection.clear();
        for (const auto& e : app->doc.elements)
            if (e.page == page)
                app->selection.push_back(e.id);
        Invalidate();
        break;
    }
    default: break;
    }
}

} // namespace encre::ui
