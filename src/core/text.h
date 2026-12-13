#pragma once
// Mise en page du texte (DirectWrite), partagée entre l'affichage et l'export : ce que l'on voit à
// l'écran est exactement ce qui sera écrit dans le PDF.
#include <windows.h>

#include <d2d1.h>
#include <dwrite_1.h>
#include <wrl/client.h>

#include <string>
#include <vector>

#include "core/model.h"

namespace encre::text {

using Microsoft::WRL::ComPtr;

IDWriteFactory* Factory();
ComPtr<IDWriteTextLayout> Layout(const Element& e);
void Measure(Element& e); // met à jour w (largeur auto) et h

// Distance entre le haut de la boîte et la ligne de base de la première ligne.
float FirstBaseline(const Element& e);

struct Run {
    ComPtr<IDWriteFontFace> face;
    float em = 0;
    bool sideways = false;
    std::vector<uint16_t> glyphs;
    std::vector<Pt> pos; // origine de chaque glyphe (ligne de base), en points, relative à la boîte
    std::wstring text;
    float x = 0, y = 0, width = 0;
};
struct Capture {
    std::vector<Run> runs;
    std::vector<Box> rects; // soulignés et barrés
};
bool CaptureLayout(const Element& e, Capture& out);

// Contour d'un glyphe à la taille `em` (axe Y vers le bas, origine sur la ligne de base).
bool GlyphOutline(IDWriteFontFace* face, uint16_t glyph, float em, bool sideways, std::vector<PathCmd>& out,
                  bool& evenOdd);

std::vector<std::wstring> SystemFamilies();
bool HasFamily(const std::wstring& name);

} // namespace encre::text
