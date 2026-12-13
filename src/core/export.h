#pragma once
#include <functional>
#include <string>
#include <vector>

#include "core/model.h"

namespace encre {

struct PageSize {
    float w = 0, h = 0; // points, page telle qu'affichée
};

// Rend une page en JPEG (mode image, pour les PDF chiffrés ou illisibles).
using RasterFn = std::function<bool(int page, int pixelWidth, std::string& jpeg, int& pxW, int& pxH)>;

struct ExportResult {
    bool ok = false;
    bool rasterized = false;
    std::string bytes;
    std::wstring error;
};

// Écrit le PDF final. Par défaut : mise à jour incrémentale du PDF d'origine (texte et vecteurs
// d'origine intacts, les éléments ajoutés sont « aplatis » dans le contenu des pages). Le projet
// Encre est joint au fichier pour pouvoir le rouvrir et continuer à le modifier.
ExportResult Export(const std::string& base, const std::vector<Element>& elements, const std::vector<PageSize>& pages,
                    const RasterFn& raster, bool forceRaster = false);

// Si `bytes` a été produit par Encre : renvoie le PDF d'origine et les éléments modifiables.
bool ReadEmbedded(const std::string& bytes, std::string& base, std::vector<Element>& elements);

// Champs de formulaire (AcroForm) d'un PDF, en coordonnées d'affichage.
struct FormField {
    int page = 0;
    float x = 0, y = 0, w = 0, h = 0;
    bool checkbox = false;
    bool comb = false;
    int maxLen = 0;
    bool multiline = false;
    std::wstring name;
};
std::vector<FormField> ReadFormFields(const std::string& bytes, const std::vector<PageSize>& pages);

} // namespace encre
