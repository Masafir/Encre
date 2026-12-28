#pragma once
#include <windows.h>

#include <d2d1.h>
#include <dwrite_1.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "core/export.h"
#include "core/model.h"
#include "core/pdfview.h"
#include "core/settings.h"

namespace encre::ui {

using Microsoft::WRL::ComPtr;

constexpr UINT WM_PAGE_READY = WM_APP + 1;
constexpr UINT WM_NEW_VERSION = WM_APP + 2; // une nouvelle version est peut-être connue
constexpr UINT_PTR kCaretTimer = 1, kTooltipTimer = 2, kToastTimer = 3, kAutoScrollTimer = 4;

// Hauteurs et largeurs de l'interface (DIP).
constexpr float kTopH = 56.f, kPropsH = 46.f, kPanelW = 300.f, kPageGap = 18.f, kCanvasPad = 28.f;

enum class Tool {
    Select,
    Text,
    Date,
    Mark,      // forme choisie dans settings.mark
    Signature,
    Initials,
    Pen,
    Highlight,
    Whiteout,
    Rect,
    Ellipse,
    Line,
    Image,
    Count
};

enum class Action {
    None,
    Tool,       // index : Tool ; index2 : forme de coche pour Tool::Mark
    Open,
    Save,
    SaveAs,
    Undo,
    Redo,
    Help,
    Menu,
    TogglePanel,
    // Barre de propriétés
    FontPicker,
    SizeDown,
    SizeUp,
    SizePicker,
    Bold,
    Italic,
    Underline,
    Strike,
    ColorPicker, // index : 0 couleur principale, 1 fond / remplissage
    Align,
    SpacingDown,
    SpacingUp,
    LeadingDown,
    LeadingUp,
    FillToggle,
    WidthToggle,
    MarkShape,
    MarkSizeDown,
    MarkSizeUp,
    LineWidthDown,
    LineWidthUp,
    OpacityDown,
    OpacityUp,
    FilledToggle,
    StrokedToggle,
    SnapToggle,
    Duplicate,
    AllPages,
    Delete,
    Front,
    Back,
    ChangeSignature,
    // Panneau
    PanelItem,
    PanelDup,
    PanelDel,
    PanelFields,
    PanelNext,
    // Navigation
    ZoomIn,
    ZoomOut,
    ZoomFit,
    PrevPage,
    NextPage,
    Recent,
    ToastAction,
    ToastClose,
    // Fenêtres superposées
    PopupItem,
    Swatch,
    SwatchCustom,
    SwatchNone,
    SigTab,
    SigClear,
    SigColor,
    SigWidth,
    SigFont,
    SigInput,
    SigImport,
    SigRemoveBg,
    SigRemember,
    SigCancel,
    SigPlace,
    SigSaved,
    SigSavedDelete,
    PwInput,
    PwOk,
    PwCancel,
    HelpClose,
    Update,
    More,
    Backdrop,
};

struct Hit {
    D2D1_RECT_F rect;
    Action action;
    int index;
    std::wstring tip;
};

struct Theme {
    D2D1_COLOR_F bg, surface, hover, border, ink, muted, faint, accent, accentHover, accentInk, accentSoft, success,
        danger, canvas, shadow, select;
};

struct PageView {
    PageSize size;                  // points
    ComPtr<ID2D1Bitmap> bitmap;
    int bitmapW = 0;                // largeur en pixels du rendu disponible
    int requestedW = 0;
    std::vector<uint8_t> pixels;    // copie CPU pour la détection des cases
    int pxW = 0, pxH = 0;
    float top = 0;                  // position verticale dans le défilement (DIP, à l'échelle courante)
};

// Édition de texte en place.
struct TextEdit {
    uint32_t id = 0;
    size_t caret = 0, anchor = 0;
    bool selecting = false;
    bool dirty = false;    // un instantané d'annulation a déjà été pris pour cette session
    bool created = false;  // élément créé pour cette édition (supprimé s'il reste vide)
    bool caretOn = true;
    float goalX = -1;
};

// Saisie d'une ligne (nom pour la signature, mot de passe, filtre de polices).
struct LineInput {
    std::wstring text;
    size_t caret = 0, anchor = 0;
    bool password = false;
};

enum class Drag {
    None,
    Move,
    Resize,
    Create,    // tracé d'une zone pour un nouvel élément
    Rubber,    // sélection rectangle
    Pan,
    Ink,       // stylo libre
    SigPad,    // dessin dans la boîte de signature
    PanelScroll,
    TextSelect,
};

enum class Overlay { None, Fonts, Colors, Sizes, Signature, Password, Help };

struct Popup {
    D2D1_RECT_F rect{};
    int target = 0; // couleurs : 0 principale, 1 fond
    float scroll = 0;
    LineInput filter;
    std::vector<std::wstring> items;
    int hover = -1;
};

struct SigDialog {
    bool initials = false;
    int tab = 0; // 0 dessiner, 1 écrire, 2 importer
    std::vector<std::vector<Pt>> strokes; // DIP dans la zone de dessin
    D2D1_RECT_F pad{};
    uint32_t color = 0x1A3A8F;
    int width = 1; // 0 fin, 1 moyen, 2 épais
    LineInput name;
    int font = 0;
    std::vector<std::wstring> fonts;
    std::shared_ptr<ImageData> image;
    bool removeBg = true;
    bool remember = true;
    bool focusName = false;
};

struct Toast {
    std::wstring text;
    std::wstring action;
    int kind = 0; // 0 info, 1 succès, 2 erreur
    int actionId = 0;
    ULONGLONG until = 0;
};

enum ToastActionId { kToastNone, kToastOpenFile, kToastOpenFolder, kToastAllPages, kToastUndo };

struct App {
    HWND hwnd = nullptr;
    HICON appIcon = nullptr;
    float dpi = 96.f;
    bool dark = false;
    Theme theme{};
    Settings settings;
    std::vector<SavedSignature> signatures;

    // Document
    std::wstring path;      // fichier ouvert
    std::wstring outPath;   // fichier d'enregistrement
    std::string base;       // octets du PDF d'origine (sans les ajouts d'Encre)
    std::wstring password;
    Document doc;
    int savedVersion = 0;
    std::vector<PageView> pages;
    std::vector<FormField> fields;
    PdfView view;
    bool hasDoc = false;

    // Vue
    float zoom = 1.f; // 1 = 100 % (1 pt = 4/3 DIP)
    float scrollX = 0, scrollY = 0;
    float contentW = 0, contentH = 0;
    D2D1_RECT_F canvas{};

    // Outils et sélection
    Tool tool = Tool::Select;
    std::vector<uint32_t> selection;
    TextEdit edit;
    std::vector<Element> clipboard;
    DWORD clipboardSeq = 0;
    std::unique_ptr<Element> placing; // signature / image qui suit la souris avant d'être posée
    uint32_t replaceId = 0;           // signature à remplacer par la prochaine choisie (« Changer »)
    bool spaceDown = false;           // Espace maintenu : déplacement de la vue
    ULONGLONG lastInkTick = 0;        // pour regrouper les traits d'un même mot écrit au stylo
    uint32_t lastInkId = 0;

    // Interaction
    Drag drag = Drag::None;
    D2D1_POINT_2F pressDip{}, lastDip{}, mouse{};
    int pressPage = -1;
    Pt pressPt{};              // points de page
    int handle = -1;           // poignée de redimensionnement
    std::vector<Element> dragStart; // état des éléments sélectionnés au début du glisser
    bool dragMoved = false;
    bool dragDuplicated = false;
    Element creating;          // élément en cours de tracé
    bool tracking = false;
    D2D1_RECT_F rubber{};
    std::vector<D2D1_POINT_2F> guides; // lignes d'alignement (x ou y en DIP ; x<0 → horizontale)
    float guideX = -1, guideY = -1;

    // Interface
    std::vector<Hit> hits;
    Action hoverAction = Action::None;
    int hoverIndex = -1;
    std::wstring tip;
    D2D1_POINT_2F tipAt{};
    bool tipVisible = false;
    float panelScroll = 0, panelContentH = 0;
    D2D1_RECT_F panelRect{};
    Overlay overlay = Overlay::None;
    Popup popup;
    SigDialog sig;
    LineInput pwInput;
    Toast toast;
    std::vector<std::wstring> families;

    // Direct2D / DirectWrite
    ComPtr<ID2D1Factory> d2d;
    ComPtr<ID2D1HwndRenderTarget> target;
    ComPtr<ID2D1SolidColorBrush> brush;
    ComPtr<ID2D1StrokeStyle> dashed, roundStroke, flatStroke;
    ComPtr<IDWriteFactory> dwrite;
    ComPtr<IDWriteTextFormat> title, body, bodyBold, caption, captionBold, button, icon, iconSmall, iconLarge, big;
    ComPtr<IWICImagingFactory> wic;
    std::map<uint32_t, std::pair<std::wstring, ComPtr<IDWriteTextLayout>>> layouts; // cache par élément
    std::map<const ImageData*, ComPtr<ID2D1Bitmap>> images;
};

extern App* app;

inline float Px(float dip) {
    return dip * app->dpi / 96.f;
}
inline float Dip(int px) {
    return px * 96.f / app->dpi;
}
inline float Scale() { // DIP par point PDF
    return app->zoom * 96.f / 72.f;
}

// ---- theme.cpp : dessin de base
D2D1_COLOR_F Hex(uint32_t rgb, float a = 1.f);
D2D1_COLOR_F Rgb(uint32_t rgb, float a = 1.f);
D2D1_COLOR_F WithAlpha(D2D1_COLOR_F c, float a);
D2D1_RECT_F Rect(float l, float t, float r, float b);
D2D1_RECT_F Deflate(D2D1_RECT_F r, float d);
bool Contains(D2D1_RECT_F r, D2D1_POINT_2F p);
ID2D1SolidColorBrush* Brush(D2D1_COLOR_F c);
void Fill(D2D1_RECT_F r, float radius, D2D1_COLOR_F c);
void Stroke(D2D1_RECT_F r, float radius, D2D1_COLOR_F c, float width = 1.f, ID2D1StrokeStyle* style = nullptr);
void Text(std::wstring_view s, IDWriteTextFormat* f, D2D1_RECT_F r, D2D1_COLOR_F c,
          DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING);
float TextWidth(IDWriteTextFormat* f, std::wstring_view s);
void Glyph(wchar_t g, D2D1_RECT_F r, D2D1_COLOR_F c, IDWriteTextFormat* f = nullptr);
void AddHit(D2D1_RECT_F r, Action a, int index = -1, std::wstring tip = {});
bool Hovered(Action a, int index = -1);
ComPtr<IDWriteTextFormat> MakeFormat(const wchar_t* family, float size, DWRITE_FONT_WEIGHT weight,
                                     bool center = true);
void CreateResources();
void ApplyTheme();
ComPtr<ID2D1PathGeometry> BuildPath(const std::vector<PathCmd>& path, float scale, D2D1_POINT_2F offset,
                                    bool filled);
void DrawItems(const std::vector<DrawItem>& items, float scale, D2D1_POINT_2F offset);
ID2D1Bitmap* ImageBitmap(const std::shared_ptr<ImageData>& img);
void DrawToolIcon(Tool t, int markShape, D2D1_RECT_F r, D2D1_COLOR_F c);
// Bouton : renvoie sa largeur.
float Button(float x, float y, float h, std::wstring_view label, Action a, int index, bool primary, wchar_t glyph = 0,
             bool enabled = true, std::wstring tip = {}, bool active = false);
float IconButton(float x, float y, float size, wchar_t glyph, Action a, int index, std::wstring tip,
                 bool active = false, bool enabled = true);
void DrawLineInput(const LineInput& in, D2D1_RECT_F r, bool focused, std::wstring_view placeholder,
                   IDWriteTextFormat* f = nullptr);

// ---- canvas.cpp : pages et éléments
void LayoutPages();
void ClampScroll();
D2D1_RECT_F PageRect(int page);           // DIP à l'écran
int PageAt(D2D1_POINT_2F p, bool nearest); // -1 si hors page
Pt ToPage(int page, D2D1_POINT_2F p);
D2D1_POINT_2F ToScreen(int page, Pt p);
D2D1_RECT_F ElementRect(const Element& e); // DIP
void PaintCanvas();
void RequestRenders();
void OnPageReady();
uint32_t HitElement(D2D1_POINT_2F p);
int HitHandle(D2D1_POINT_2F p);
void SetZoom(float zoom, D2D1_POINT_2F anchor);
void ZoomFit();
void ScrollToElement(const Element& e);
void ScrollToPage(int page);
int CurrentPage();
IDWriteTextLayout* LayoutFor(const Element& e);
bool DetectBox(int page, Pt at, Box& out, float maxSize);
bool DetectLine(int page, Pt at, float& lineY);
const FormField* FieldAt(int page, Pt p);

// ---- chrome.cpp : barres, panneau, fenêtres superposées
void PaintChrome();
void PaintOverlay();
void OpenPopup(Overlay kind, D2D1_RECT_F anchor, int target = 0);
void ClosePopup();
void PopupWheel(float delta);
bool PopupKey(WPARAM key);
void PopupChar(wchar_t ch);
void ShowToast(std::wstring text, int kind = 0, std::wstring action = {}, int actionId = 0, int seconds = 5);
std::wstring ElementLabel(const Element& e);
std::vector<uint32_t> PanelOrder();

// ---- editing.cpp : texte en place et saisies
void BeginEdit(uint32_t id, bool created, D2D1_POINT_2F* at = nullptr);
void EndEdit();
bool EditKey(WPARAM key);
void EditChar(wchar_t ch);
void EditMouse(D2D1_POINT_2F p, bool extend);
void EditPaste(const std::wstring& text);
void PaintEdit();
bool LineKey(LineInput& in, WPARAM key);
void LineChar(LineInput& in, wchar_t ch);
size_t PrevWord(const std::wstring& s, size_t i);
size_t NextWord(const std::wstring& s, size_t i);

// ---- signature.cpp
void OpenSignature(bool initials);
void PaintSignature();
void SignatureAction(Action a, int index);
bool SignatureKey(WPARAM key);
void SignatureChar(wchar_t ch);
void SignatureMouse(UINT msg, D2D1_POINT_2F p);
void StartPlacing(Element e);

// ---- actions.cpp : commandes
void OpenDialog();
bool OpenPath(const std::wstring& path, const std::wstring& password = {});
bool Save(bool saveAs);
bool ConfirmDiscard();
void SubmitPassword(bool ok);
void SetTool(Tool t, int mark = -1);
void Select(uint32_t id, bool add = false);
void SelectNone();
bool IsSelected(uint32_t id);
std::vector<Element*> Selected();
void DeleteSelection();
void DuplicateSelection(float dx = 10, float dy = 10);
void CopyToAllPages();
void CopySelection(bool cut);
void Paste();
void Nudge(float dx, float dy);
void UndoRedo(bool redo);
void Changed();          // après toute modification
void ApplyStyle(Action a, int index); // propriétés de la barre
void SetColor(int target, uint32_t color); // 0xFF000000 : aucune couleur (remplissage)
Element Proto(Tool t);                      // style par défaut du prochain élément de cet outil
void PopupClick(Action a, int index);
std::wstring ClipboardText();
void SetClipboardText(const std::wstring& text);
void PlaceAt(Tool t, int page, Pt p, bool snap);
Element NewText(int page, Pt p);
void InsertImage();
void PrepareFields();
void NextField(bool back);
void ShowContextMenu(POINT screen);
void BringToFront(bool front);
void UpdateTitle();
void MarkChanged();
std::wstring Today();

// ---- window.cpp
void Invalidate();
int Run(const std::wstring& file);

} // namespace encre::ui
