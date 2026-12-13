// Édition du texte directement sur la page (WYSIWYG), et champs de saisie d'une ligne.
#include <algorithm>
#include <cwctype>
#include <functional>

#include "core/text.h"
#include "ui/app.h"

namespace encre::ui {

std::wstring ClipboardText() {
    std::wstring s;
    if (!OpenClipboard(app->hwnd))
        return s;
    if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) {
        if (auto* p = static_cast<const wchar_t*>(GlobalLock(h))) {
            s = p;
            GlobalUnlock(h);
        }
    }
    CloseClipboard();
    s.erase(std::remove(s.begin(), s.end(), L'\r'), s.end());
    return s;
}

void SetClipboardText(const std::wstring& text) {
    if (!OpenClipboard(app->hwnd))
        return;
    EmptyClipboard();
    std::wstring crlf;
    for (wchar_t c : text) {
        if (c == L'\n')
            crlf += L'\r';
        crlf += c;
    }
    HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, (crlf.size() + 1) * sizeof(wchar_t));
    if (g) {
        memcpy(GlobalLock(g), crlf.c_str(), (crlf.size() + 1) * sizeof(wchar_t));
        GlobalUnlock(g);
        SetClipboardData(CF_UNICODETEXT, g);
    }
    CloseClipboard();
}

size_t PrevWord(const std::wstring& s, size_t i) {
    while (i > 0 && std::iswspace(s[i - 1]))
        --i;
    while (i > 0 && !std::iswspace(s[i - 1]))
        --i;
    return i;
}
size_t NextWord(const std::wstring& s, size_t i) {
    while (i < s.size() && !std::iswspace(s[i]))
        ++i;
    while (i < s.size() && std::iswspace(s[i]))
        ++i;
    return i;
}

namespace {

Element* Editing() {
    return app->edit.id ? app->doc.Find(app->edit.id) : nullptr;
}

void ResetCaret() {
    app->edit.caretOn = true;
    SetTimer(app->hwnd, kCaretTimer, GetCaretBlinkTime(), nullptr);
}

void Modify(const std::function<void(Element&)>& fn) {
    Element* e = Editing();
    if (!e)
        return;
    if (!app->edit.dirty) {
        app->doc.Checkpoint();
        app->edit.dirty = true;
        e = Editing();
    }
    fn(*e);
    text::Measure(*e);
    MarkChanged();
}

void ReplaceSelection(const std::wstring& with) {
    Modify([&](Element& e) {
        size_t a = std::min(app->edit.anchor, app->edit.caret), b = std::max(app->edit.anchor, app->edit.caret);
        a = std::min(a, e.text.size());
        b = std::min(b, e.text.size());
        e.text.replace(a, b - a, with);
        app->edit.caret = app->edit.anchor = a + with.size();
    });
    app->edit.goalX = -1;
}

size_t HitIndex(const Element& e, Pt local) {
    auto* layout = LayoutFor(e);
    if (!layout)
        return e.text.size();
    BOOL trailing = FALSE, inside = FALSE;
    DWRITE_HIT_TEST_METRICS m{};
    layout->HitTestPoint(local.x, local.y, &trailing, &inside, &m);
    size_t i = m.textPosition + (trailing ? m.length : 0);
    return std::min(i, e.text.size());
}

void CaretPos(const Element& e, size_t index, float& x, float& y, float& h) {
    auto* layout = LayoutFor(e);
    x = y = 0;
    h = e.size * 1.2f;
    if (!layout)
        return;
    DWRITE_HIT_TEST_METRICS m{};
    layout->HitTestTextPosition(UINT32(index), FALSE, &x, &y, &m);
    y = m.top;
    h = m.height;
}

} // namespace

void BeginEdit(uint32_t id, bool created, D2D1_POINT_2F* at) {
    if (app->edit.id && app->edit.id != id)
        EndEdit();
    Element* e = app->doc.Find(id);
    if (!e || e->kind != Kind::Text)
        return;
    app->selection = {id};
    app->edit = TextEdit();
    app->edit.id = id;
    app->edit.created = created;
    size_t pos = e->text.size();
    if (at) {
        Pt p = ToPage(e->page, *at);
        pos = HitIndex(*e, {p.x - e->x, p.y - e->y});
    }
    app->edit.caret = app->edit.anchor = pos;
    ResetCaret();
    Invalidate();
}

void EndEdit() {
    if (!app->edit.id)
        return;
    uint32_t id = app->edit.id;
    bool created = app->edit.created;
    app->edit = TextEdit();
    KillTimer(app->hwnd, kCaretTimer);
    if (Element* e = app->doc.Find(id)) {
        // Un texte vide n'a pas de raison d'exister, sauf une zone de champ préparée.
        if (e->text.empty() && e->role != "field") {
            if (!created)
                app->doc.Checkpoint();
            app->doc.Remove(id);
            app->selection.clear();
            MarkChanged();
        } else {
            text::Measure(*e);
        }
    }
    Invalidate();
}

void EditPaste(const std::wstring& text) {
    if (Editing())
        ReplaceSelection(text);
}

bool EditKey(WPARAM key) {
    Element* e = Editing();
    if (!e)
        return false;
    bool shift = GetKeyState(VK_SHIFT) < 0, ctrl = GetKeyState(VK_CONTROL) < 0;
    auto& ed = app->edit;
    size_t n = e->text.size();
    ed.caret = std::min(ed.caret, n);
    ed.anchor = std::min(ed.anchor, n);
    auto move = [&](size_t to, bool keepGoal = false) {
        ed.caret = to;
        if (!shift)
            ed.anchor = to;
        if (!keepGoal)
            ed.goalX = -1;
        ResetCaret();
        Invalidate();
    };
    switch (key) {
    case VK_LEFT:
        if (!shift && ed.anchor != ed.caret)
            move(std::min(ed.anchor, ed.caret));
        else
            move(ctrl ? PrevWord(e->text, ed.caret) : ed.caret > 0 ? ed.caret - 1 : 0);
        return true;
    case VK_RIGHT:
        if (!shift && ed.anchor != ed.caret)
            move(std::max(ed.anchor, ed.caret));
        else
            move(ctrl ? NextWord(e->text, ed.caret) : std::min(n, ed.caret + 1));
        return true;
    case VK_UP:
    case VK_DOWN: {
        float x, y, h;
        CaretPos(*e, ed.caret, x, y, h);
        if (ed.goalX < 0)
            ed.goalX = x;
        float ty = key == VK_UP ? y - h * 0.5f : y + h * 1.5f;
        if (ty < 0) {
            move(0, true);
        } else if (ty > e->h) {
            move(n, true);
        } else {
            move(HitIndex(*e, {ed.goalX, ty}), true);
        }
        return true;
    }
    case VK_HOME:
    case VK_END: {
        if (ctrl) {
            move(key == VK_HOME ? 0 : n);
            return true;
        }
        float x, y, h;
        CaretPos(*e, ed.caret, x, y, h);
        move(HitIndex(*e, {key == VK_HOME ? -1000.f : 100000.f, y + h / 2}));
        return true;
    }
    case VK_BACK:
        if (ed.anchor == ed.caret) {
            if (ed.caret == 0)
                return true;
            ed.anchor = ctrl ? PrevWord(e->text, ed.caret) : ed.caret - 1;
            if (!ctrl && ed.anchor > 0 && IS_LOW_SURROGATE(e->text[ed.anchor]))
                --ed.anchor;
        }
        ReplaceSelection(L"");
        ResetCaret();
        return true;
    case VK_DELETE:
        if (ed.anchor == ed.caret) {
            if (ed.caret >= n)
                return true;
            ed.anchor = ctrl ? NextWord(e->text, ed.caret) : ed.caret + 1;
            if (!ctrl && ed.anchor < n && IS_LOW_SURROGATE(e->text[ed.anchor]))
                ++ed.anchor;
        }
        ReplaceSelection(L"");
        ResetCaret();
        return true;
    case VK_RETURN:
        if (ctrl) {
            EndEdit();
            return true;
        }
        ReplaceSelection(L"\n");
        ResetCaret();
        return true;
    case VK_ESCAPE:
        EndEdit();
        return true;
    case VK_TAB:
        NextField(shift);
        return true;
    }
    if (ctrl) {
        size_t a = std::min(ed.anchor, ed.caret), b = std::max(ed.anchor, ed.caret);
        switch (key) {
        case 'A':
            ed.anchor = 0;
            ed.caret = n;
            Invalidate();
            return true;
        case 'C':
        case 'X':
            if (b > a) {
                SetClipboardText(e->text.substr(a, b - a));
                if (key == 'X')
                    ReplaceSelection(L"");
            }
            return true;
        case 'V': {
            std::wstring s = ClipboardText();
            if (!s.empty())
                ReplaceSelection(s);
            return true;
        }
        case 'B':
            ApplyStyle(Action::Bold, 0);
            return true;
        case 'I':
            ApplyStyle(Action::Italic, 0);
            return true;
        case 'U':
            ApplyStyle(Action::Underline, 0);
            return true;
        case 'Z':
        case 'Y':
            return false; // annuler / rétablir : géré par la fenêtre
        }
        return true; // les autres raccourcis Ctrl ne doivent pas agir sur la sélection pendant la saisie
    }
    return false;
}

void EditChar(wchar_t ch) {
    if (!Editing() || ch < 32 || ch == 127)
        return;
    ReplaceSelection(std::wstring(1, ch));
    ResetCaret();
}

void EditMouse(D2D1_POINT_2F p, bool extend) {
    Element* e = Editing();
    if (!e)
        return;
    Pt pt = ToPage(e->page, p);
    size_t i = HitIndex(*e, {pt.x - e->x, pt.y - e->y});
    app->edit.caret = i;
    if (!extend)
        app->edit.anchor = i;
    app->edit.goalX = -1;
    ResetCaret();
    Invalidate();
}

void PaintEdit() {
    Element* e = Editing();
    if (!e)
        return;
    const auto& t = app->theme;
    auto r = ElementRect(*e);
    Stroke(Deflate(r, -4), 3, WithAlpha(t.select, 0.8f), 1.f, app->dashed.Get());
    auto* layout = LayoutFor(*e);
    if (!layout)
        return;
    float s = Scale();
    auto origin = ToScreen(e->page, {e->x, e->y});
    size_t a = std::min(app->edit.anchor, app->edit.caret), b = std::max(app->edit.anchor, app->edit.caret);
    if (b > a) {
        DWRITE_HIT_TEST_METRICS m[64];
        UINT32 count = 0;
        layout->HitTestTextRange(UINT32(a), UINT32(b - a), 0, 0, m, 64, &count);
        for (UINT32 i = 0; i < count; ++i)
            Fill(Rect(origin.x + m[i].left * s, origin.y + m[i].top * s, origin.x + (m[i].left + m[i].width) * s,
                      origin.y + (m[i].top + m[i].height) * s),
                 0, WithAlpha(t.select, 0.28f));
    }
    if (app->edit.caretOn) {
        float x, y, h;
        CaretPos(*e, app->edit.caret, x, y, h);
        app->target->DrawLine({origin.x + x * s, origin.y + y * s}, {origin.x + x * s, origin.y + (y + h) * s},
                              Brush(Rgb(e->color)), std::max(1.2f, 0.06f * e->size * s));
    }
}

// ---- Saisie d'une ligne ----

bool LineKey(LineInput& in, WPARAM key) {
    bool shift = GetKeyState(VK_SHIFT) < 0, ctrl = GetKeyState(VK_CONTROL) < 0;
    size_t n = in.text.size();
    auto move = [&](size_t to) {
        in.caret = to;
        if (!shift)
            in.anchor = to;
        app->edit.caretOn = true;
        Invalidate();
    };
    auto erase = [&] {
        size_t a = std::min(in.anchor, in.caret), b = std::max(in.anchor, in.caret);
        in.text.erase(a, b - a);
        in.caret = in.anchor = a;
        Invalidate();
    };
    switch (key) {
    case VK_LEFT:
        move(ctrl ? PrevWord(in.text, in.caret) : in.caret > 0 ? in.caret - 1 : 0);
        return true;
    case VK_RIGHT:
        move(ctrl ? NextWord(in.text, in.caret) : std::min(n, in.caret + 1));
        return true;
    case VK_HOME:
        move(0);
        return true;
    case VK_END:
        move(n);
        return true;
    case VK_BACK:
        if (in.anchor == in.caret && in.caret > 0)
            in.anchor = ctrl ? PrevWord(in.text, in.caret) : in.caret - 1;
        erase();
        return true;
    case VK_DELETE:
        if (in.anchor == in.caret && in.caret < n)
            in.anchor = ctrl ? NextWord(in.text, in.caret) : in.caret + 1;
        erase();
        return true;
    }
    if (ctrl && key == 'A') {
        in.anchor = 0;
        in.caret = n;
        Invalidate();
        return true;
    }
    if (ctrl && key == 'V') {
        std::wstring s = ClipboardText();
        s.erase(std::remove(s.begin(), s.end(), L'\n'), s.end());
        erase();
        in.text.insert(in.caret, s);
        in.caret = in.anchor = in.caret + s.size();
        return true;
    }
    if (ctrl && (key == 'C' || key == 'X') && !in.password) {
        size_t a = std::min(in.anchor, in.caret), b = std::max(in.anchor, in.caret);
        if (b > a) {
            SetClipboardText(in.text.substr(a, b - a));
            if (key == 'X')
                erase();
        }
        return true;
    }
    return false;
}

void LineChar(LineInput& in, wchar_t ch) {
    if (ch < 32 || ch == 127)
        return;
    size_t a = std::min(in.anchor, in.caret), b = std::max(in.anchor, in.caret);
    in.text.replace(a, b - a, 1, ch);
    in.caret = in.anchor = a + 1;
    app->edit.caretOn = true;
    Invalidate();
}

} // namespace encre::ui
