// Test de bout en bout : ajoute des éléments à un PDF, exporte, relit et rend la page 1 en PNG.
#include <windows.h>

#include <shlwapi.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <cstdio>
#include <fstream>
#include <sstream>

#include "core/export.h"
#include "core/pdfview.h"
#include "core/text.h"

using namespace encre;
using Microsoft::WRL::ComPtr;

static std::string ReadAll(const wchar_t* p) {
    std::ifstream f(p, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

static bool SavePng(const RenderResult& r, const wchar_t* path) {
    ComPtr<IWICImagingFactory> wic;
    CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic));
    ComPtr<IWICStream> s;
    ComPtr<IWICBitmapEncoder> enc;
    ComPtr<IWICBitmapFrameEncode> frame;
    wic->CreateStream(&s);
    s->InitializeFromFilename(path, GENERIC_WRITE);
    wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc);
    enc->Initialize(s.Get(), WICBitmapEncoderNoCache);
    enc->CreateNewFrame(&frame, nullptr);
    frame->Initialize(nullptr);
    frame->SetSize(r.w, r.h);
    WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppPBGRA;
    frame->SetPixelFormat(&fmt);
    frame->WritePixels(r.h, r.w * 4, UINT(r.bgra.size()), const_cast<BYTE*>(r.bgra.data()));
    frame->Commit();
    return SUCCEEDED(enc->Commit());
}

int wmain(int argc, wchar_t** argv) {
    if (argc < 4)
        return 2;
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    bool raster = argc > 4;
    std::string bytes = ReadAll(argv[1]);
    PdfView view;
    std::wstring err;
    bool needPw;
    if (!view.Open(bytes, L"", err, needPw)) {
        wprintf(L"open failed: %s\n", err.c_str());
        return 1;
    }
    auto sizes = view.Sizes();
    printf("pages=%zu size0=%.1fx%.1f\n", sizes.size(), sizes[0].w, sizes[0].h);
    std::vector<Element> els;
    Element t;
    t.kind = Kind::Text;
    t.text = L"Bonjour Éloïse — fait à Nantes, le 13/12/2026 ✓";
    t.font = L"Arial";
    t.size = 14;
    t.color = 0x1A3A8F;
    t.x = 60;
    t.y = 60;
    text::Measure(t);
    els.push_back(t);
    Element t2 = t;
    t2.text = L"Texte gras italique souligné\navec retour à la ligne automatique dans une boîte de largeur fixe";
    t2.font = L"Georgia";
    t2.bold = t2.italic = t2.underline = true;
    t2.autoWidth = false;
    t2.w = 220;
    t2.y = 90;
    t2.hasFill = true;
    t2.fill = 0xFFF3B0;
    t2.color = 0xB00020;
    text::Measure(t2);
    els.push_back(t2);
    Element comb = t;
    comb.text = L"75001";
    comb.font = L"Courier New";
    comb.spacing = 9;
    comb.y = 150;
    comb.color = 0;
    text::Measure(comb);
    els.push_back(comb);
    float mx = 60;
    for (int m = 0; m < int(MarkShape::Count); ++m) {
        Element k;
        k.kind = Kind::Mark;
        k.mark = MarkShape(m);
        k.x = mx;
        k.y = 190;
        k.w = k.h = 16;
        k.color = 0x1A3A8F;
        els.push_back(k);
        mx += 26;
    }
    Element hl;
    hl.kind = Kind::Shape;
    hl.filled = true;
    hl.stroked = false;
    hl.fill = 0xFFE14D;
    hl.opacity = 0.45f;
    hl.multiply = true;
    hl.x = 55;
    hl.y = 58;
    hl.w = 200;
    hl.h = 20;
    els.push_back(hl);
    Element el;
    el.kind = Kind::Shape;
    el.shape = ShapeKind::Ellipse;
    el.color = 0xD2423C;
    el.lineWidth = 1.5f;
    el.x = 300;
    el.y = 180;
    el.w = 80;
    el.h = 30;
    els.push_back(el);
    Element ink;
    ink.kind = Kind::Ink;
    ink.role = "signature";
    ink.x = 300;
    ink.y = 230;
    ink.w = 150;
    ink.h = 60;
    ink.color = 0x1A3A8F;
    std::vector<Pt> s;
    for (int i = 0; i <= 40; ++i) {
        float u = i / 40.f;
        s.push_back({u, 0.5f + 0.35f * sinf(u * 12.f) * (1 - u)});
    }
    ink.strokes.push_back(s);
    els.push_back(ink);
    Element ln;
    ln.kind = Kind::Line;
    ln.x = 60;
    ln.y = 240;
    ln.w = 200;
    ln.h = 0;
    ln.lineWidth = 1.2f;
    ln.color = 0x000000;
    els.push_back(ln);

    RasterFn rf = [&](int page, int width, std::string& jpeg, int& w, int& h) {
        return view.RenderJpeg(page, width, jpeg, w, h);
    };
    auto res = Export(bytes, els, sizes, rf, raster);
    printf("export ok=%d raster=%d bytes=%zu (orig %zu)\n", res.ok, res.rasterized, res.bytes.size(), bytes.size());
    if (!res.ok)
        return 1;
    std::ofstream(argv[2], std::ios::binary).write(res.bytes.data(), res.bytes.size());
    std::string base;
    std::vector<Element> back;
    bool emb = ReadEmbedded(res.bytes, base, back);
    printf("embedded=%d elements=%zu baseSame=%d\n", emb, back.size(), base == bytes);
    PdfView v2;
    if (!v2.Open(res.bytes, L"", err, needPw)) {
        wprintf(L"reopen failed: %s\n", err.c_str());
        return 1;
    }
    RenderResult r;
    if (!v2.RenderPixels(0, 1000, r))
        return 1;
    SavePng(r, argv[3]);
    printf("rendered %dx%d\n", r.w, r.h);
    return 0;
}
