#pragma once
#include <windows.h>

#include <string>
#include <vector>

#include "core/model.h"

namespace encre {

struct Settings {
    Element text;      // style du prochain texte (police, taille, couleur…)
    MarkShape mark = MarkShape::Cross;
    float markSize = 11.f;
    uint32_t markColor = 0x000000;
    uint32_t inkColor = 0x1A3A8F; // encre bleue pour les signatures
    uint32_t shapeColor = 0xD2423C;
    uint32_t penColor = 0x1A3A8F;
    float lineWidth = 1.5f;
    float penWidth = 1.2f;
    bool snap = true; // aimanter coches et textes aux cases du document
    std::vector<std::wstring> recent;
    RECT window{};
    bool maximized = false;
    bool panel = true;
};

struct SavedSignature {
    std::string role; // "signature" ou "initials"
    Element element;
};

std::wstring AppDataDir();
Settings LoadSettings();
void SaveSettings(const Settings& s);
std::vector<SavedSignature> LoadSignatures();
void SaveSignatures(const std::vector<SavedSignature>& list);
bool ReadFileBytes(const std::wstring& path, std::string& out);
bool WriteFileAtomic(const std::wstring& path, const std::string& bytes);

} // namespace encre
