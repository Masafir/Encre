#pragma once
// Modèle du document : les éléments posés sur les pages. Coordonnées en points PDF (1/72 pouce),
// origine en haut à gauche de la page telle qu'elle s'affiche (rotation déjà appliquée).
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "core/json.h"

namespace encre {

enum class Kind : uint8_t { Text, Mark, Shape, Line, Ink, Image };
enum class MarkShape : uint8_t { Cross, Check, SquareFill, Square, Disc, Ring, Dash, Count };
enum class ShapeKind : uint8_t { Rect, Ellipse };

struct Pt {
    float x = 0, y = 0;
};

struct ImageData {
    std::string encoded;           // fichier d'origine (PNG, JPEG…)
    bool jpeg = false;
    int w = 0, h = 0;
    std::vector<uint8_t> bgra;     // pixels décodés, alpha non prémultiplié
    bool alpha = false;
};

struct Element {
    uint32_t id = 0;
    Kind kind = Kind::Text;
    int page = 0;
    float x = 0, y = 0, w = 0, h = 0; // Line : extrémités (x,y) et (x+w, y+h)
    uint32_t color = 0x000000;        // RVB
    float opacity = 1.f;

    // Texte
    std::wstring text;
    std::wstring font = L"Arial";
    float size = 11.f;
    bool bold = false, italic = false, underline = false, strike = false;
    int align = 0;          // 0 gauche, 1 centre, 2 droite
    float spacing = 0.f;    // espacement des lettres (pt) : idéal pour les cases « peigne »
    float leading = 1.f;    // interligne (multiplicateur)
    bool autoWidth = true;  // sinon : largeur fixe w, retour à la ligne automatique
    bool hasFill = false;   // fond coloré (masquer ce qu'il y a dessous)
    uint32_t fill = 0xFFFFFF;

    // Marque, forme, ligne, encre
    MarkShape mark = MarkShape::Cross;
    ShapeKind shape = ShapeKind::Rect;
    bool stroked = true, filled = false;
    float lineWidth = 1.5f;  // pt (formes, lignes, encre : relatif à la hauteur pour l'encre, voir inkWidth)
    bool multiply = false;   // surligneur : mode de fusion « produit »
    float inkWidth = 0.035f; // épaisseur du trait d'encre, relative à la hauteur de la boîte
    std::vector<std::vector<Pt>> strokes; // encre : points normalisés 0..1 dans la boîte
    std::string role;        // "signature", "initials" : pour la liste et l'aperçu

    std::shared_ptr<ImageData> image;

    bool KeepsAspect() const {
        return kind == Kind::Ink || kind == Kind::Image || (kind == Kind::Mark);
    }
};

// Boîte englobante normalisée (gère les lignes de largeur ou hauteur négative).
struct Box {
    float l, t, r, b;
};
Box Bounds(const Element& e);

// ---- Géométrie partagée entre l'écran (Direct2D) et l'export PDF ----

struct PathCmd {
    char op; // 'M', 'L', 'C', 'Z'
    float v[6];
};
struct DrawItem {
    std::vector<PathCmd> path;
    bool fill = false, stroke = false;
    uint32_t fillColor = 0, strokeColor = 0;
    float width = 1.f;
    bool round = true;
    float opacity = 1.f;
    bool multiply = false;
};
// Formes vectorielles d'un élément (tout sauf le texte et l'image, et le fond du texte).
std::vector<DrawItem> DrawItems(const Element& e);
void AddEllipse(std::vector<PathCmd>& p, float l, float t, float r, float b);
void AddRect(std::vector<PathCmd>& p, float l, float t, float r, float b);

// ---- Document ----

class Document {
public:
    std::vector<Element> elements;

    Element* Find(uint32_t id);
    const Element* Find(uint32_t id) const;
    uint32_t NextId() {
        return ++lastId_;
    }
    Element& Add(Element e); // attribue un identifiant si besoin
    void Remove(uint32_t id);

    // Annuler / rétablir : instantanés complets (quelques Ko, les images sont partagées).
    void Checkpoint(); // à appeler AVANT une modification
    bool Undo();
    bool Redo();
    bool CanUndo() const {
        return !undo_.empty();
    }
    bool CanRedo() const {
        return !redo_.empty();
    }
    void ClearHistory() {
        undo_.clear();
        redo_.clear();
    }
    int Version() const {
        return version_;
    }
    void Touch() {
        ++version_;
    }

private:
    std::vector<std::vector<Element>> undo_, redo_;
    uint32_t lastId_ = 0;
    int version_ = 0;
};

// ---- Sérialisation ----
json::Value ToJson(const Element& e);
bool FromJson(const json::Value& v, Element& e);
std::string SaveProject(const std::vector<Element>& elements);
bool LoadProject(std::string_view text, std::vector<Element>& elements);

// Images : décodage via WIC (fichier PNG/JPEG/BMP… → pixels BGRA non prémultipliés).
std::shared_ptr<ImageData> DecodeImage(std::string encoded);
std::string EncodePng(int w, int h, const std::vector<uint8_t>& bgra);

} // namespace encre
