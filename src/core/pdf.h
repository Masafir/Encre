#pragma once
// Lecture et écriture minimales du format PDF : juste ce qu'il faut pour ajouter, par mise à jour
// incrémentale, un calque de contenu aux pages d'un document existant sans toucher à l'original.
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace encre::pdf {

enum class T : uint8_t { Null, Bool, Int, Real, Str, Name, Array, Dict, Ref, Stream };

struct KV;

struct Obj {
    T t = T::Null;
    bool b = false;
    long long i = 0;
    double r = 0;
    std::string s;      // octets d'une chaîne, ou nom sans la barre oblique
    std::vector<Obj> a; // tableau
    std::vector<KV> d;  // dictionnaire (y compris celui d'un flux)
    int num = 0, gen = 0;
    std::string data; // contenu brut (encodé) d'un flux

    bool IsNum() const {
        return t == T::Int || t == T::Real;
    }
    double Num() const {
        return t == T::Int ? double(i) : t == T::Real ? r : 0.0;
    }
    bool IsName(std::string_view n) const {
        return t == T::Name && s == n;
    }
    bool IsDict() const {
        return t == T::Dict || t == T::Stream;
    }
    const Obj* Get(std::string_view key) const;
    Obj* Get(std::string_view key);
    void Set(std::string_view key, Obj v);
    void Erase(std::string_view key);

    static Obj Int(long long v);
    static Obj Real(double v);
    static Obj Name(std::string_view n);
    static Obj Str(std::string_view bytes);
    static Obj Ref(int num, int gen = 0);
    static Obj Array(std::vector<Obj> items = {});
    static Obj Dict();
    static Obj Bool(bool v);
};

struct KV {
    std::string k;
    Obj v;
};

// Sérialisation au format PDF.
void Write(const Obj& o, std::string& out);
std::string Num(double v);

struct Page {
    int num = 0, gen = 0;
    double box[4]{};  // zone visible (CropBox ∩ MediaBox), en points PDF
    int rotate = 0;   // 0, 90, 180, 270
    Obj resources;    // ressources effectives (héritées), sous forme résolue ou référence
    bool hasResources = false;
    double Width() const {
        return (rotate % 180) ? box[3] - box[1] : box[2] - box[0];
    }
    double Height() const {
        return (rotate % 180) ? box[2] - box[0] : box[3] - box[1];
    }
};

class File {
public:
    bool Load(std::string bytes, std::string* error = nullptr);
    const std::string& Bytes() const {
        return bytes_;
    }

    Obj Resolve(const Obj& o, int depth = 0);
    Obj Object(int num);
    bool Decode(const Obj& stream, std::string& out); // applique les filtres FlateDecode (+ prédicteurs)

    Obj trailer;
    bool encrypted = false;
    bool xrefStream = false;    // la dernière section de références croisées est un flux
    long long lastXref = 0;     // position de cette section (pour /Prev)
    int size = 0;               // /Size : premier numéro d'objet libre
    bool repaired = false;      // la table a dû être reconstruite
    std::vector<Page> pages;

    struct Entry {
        uint8_t type = 0; // 0 libre, 1 en clair, 2 dans un flux d'objets
        long long off = 0;
        int gen = 0;
    };
    const std::map<int, Entry>& Entries() const {
        return xref_;
    }

private:
    bool ReadXrefChain(long long start);
    bool ReadXrefAt(long long off, std::vector<long long>& seen);
    bool Rebuild();
    bool ParseIndirectAt(long long off, int expectNum, Obj& out);
    void CollectPages();
    void WalkPages(const Obj& node, Obj inheritedRes, bool hasRes, std::vector<double> media, std::vector<double> crop,
                   int rotate, int depth, std::vector<int>& seen);

    std::string bytes_;
    std::map<int, Entry> xref_;
    std::map<int, Obj> cache_;
    std::map<int, std::vector<std::pair<int, long long>>> objStmIndex_; // flux d'objets décodés
    std::map<int, std::string> objStmData_;
    int resolving_ = 0;
};

// Analyse d'un objet PDF depuis un tampon (utilisé aussi pour les flux d'objets).
class Parser {
public:
    Parser(std::string_view buf, size_t pos = 0) : b_(buf), pos_(pos) {}
    bool Parse(Obj& out, int depth = 0);
    void SkipSpace();
    bool Keyword(std::string_view kw); // consomme le mot-clé s'il est présent
    bool ReadInt(long long& v);
    size_t Pos() const {
        return pos_;
    }
    void Seek(size_t p) {
        pos_ = p;
    }
    bool Eof() const {
        return pos_ >= b_.size();
    }

private:
    bool ParseString(Obj& out);
    bool ParseHex(Obj& out);
    bool ParseName(Obj& out);
    bool ParseNumberOrRef(Obj& out);
    std::string_view b_;
    size_t pos_;
};

bool IsWhite(char c);
bool IsDelim(char c);

} // namespace encre::pdf
