#include "core/model.h"

#include <windows.h>

#include <shlwapi.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>

namespace encre {

using Microsoft::WRL::ComPtr;

Box Bounds(const Element& e) {
    float x2 = e.x + e.w, y2 = e.y + e.h;
    return {std::min(e.x, x2), std::min(e.y, y2), std::max(e.x, x2), std::max(e.y, y2)};
}

void AddRect(std::vector<PathCmd>& p, float l, float t, float r, float b) {
    p.push_back({'M', {l, t}});
    p.push_back({'L', {r, t}});
    p.push_back({'L', {r, b}});
    p.push_back({'L', {l, b}});
    p.push_back({'Z', {}});
}

void AddEllipse(std::vector<PathCmd>& p, float l, float t, float r, float b) {
    const float k = 0.5522847f;
    float cx = (l + r) / 2, cy = (t + b) / 2, rx = (r - l) / 2, ry = (b - t) / 2;
    p.push_back({'M', {cx + rx, cy}});
    p.push_back({'C', {cx + rx, cy + ry * k, cx + rx * k, cy + ry, cx, cy + ry}});
    p.push_back({'C', {cx - rx * k, cy + ry, cx - rx, cy + ry * k, cx - rx, cy}});
    p.push_back({'C', {cx - rx, cy - ry * k, cx - rx * k, cy - ry, cx, cy - ry}});
    p.push_back({'C', {cx + rx * k, cy - ry, cx + rx, cy - ry * k, cx + rx, cy}});
    p.push_back({'Z', {}});
}

namespace {

// Trait lissé : courbes quadratiques passant par les milieux, converties en cubiques.
void SmoothStroke(std::vector<PathCmd>& p, const std::vector<Pt>& pts) {
    if (pts.empty())
        return;
    p.push_back({'M', {pts[0].x, pts[0].y}});
    if (pts.size() == 1) {
        p.push_back({'L', {pts[0].x + 0.01f, pts[0].y}});
        return;
    }
    if (pts.size() == 2) {
        p.push_back({'L', {pts[1].x, pts[1].y}});
        return;
    }
    Pt cur = pts[0];
    for (size_t i = 1; i + 1 < pts.size(); ++i) {
        Pt c = pts[i];
        Pt end{(pts[i].x + pts[i + 1].x) / 2, (pts[i].y + pts[i + 1].y) / 2};
        float c1x = cur.x + 2.f / 3 * (c.x - cur.x), c1y = cur.y + 2.f / 3 * (c.y - cur.y);
        float c2x = end.x + 2.f / 3 * (c.x - end.x), c2y = end.y + 2.f / 3 * (c.y - end.y);
        p.push_back({'C', {c1x, c1y, c2x, c2y, end.x, end.y}});
        cur = end;
    }
    p.push_back({'L', {pts.back().x, pts.back().y}});
}

} // namespace

std::vector<DrawItem> DrawItems(const Element& e) {
    std::vector<DrawItem> items;
    Box bx = Bounds(e);
    float l = bx.l, t = bx.t, r = bx.r, b = bx.b, w = r - l, h = b - t;
    auto px = [&](float fx) { return l + fx * w; };
    auto py = [&](float fy) { return t + fy * h; };
    DrawItem it;
    it.opacity = e.opacity;
    it.strokeColor = e.color;
    it.fillColor = e.color;
    switch (e.kind) {
    case Kind::Mark: {
        float s = std::min(w, h);
        switch (e.mark) {
        case MarkShape::Cross:
            it.stroke = true;
            it.width = s * 0.13f;
            it.path.push_back({'M', {px(0.2f), py(0.2f)}});
            it.path.push_back({'L', {px(0.8f), py(0.8f)}});
            it.path.push_back({'M', {px(0.8f), py(0.2f)}});
            it.path.push_back({'L', {px(0.2f), py(0.8f)}});
            break;
        case MarkShape::Check:
            it.stroke = true;
            it.width = s * 0.13f;
            it.path.push_back({'M', {px(0.14f), py(0.54f)}});
            it.path.push_back({'L', {px(0.40f), py(0.80f)}});
            it.path.push_back({'L', {px(0.88f), py(0.20f)}});
            break;
        case MarkShape::SquareFill:
            it.fill = true;
            AddRect(it.path, px(0.15f), py(0.15f), px(0.85f), py(0.85f));
            break;
        case MarkShape::Square:
            it.stroke = true;
            it.round = false;
            it.width = s * 0.1f;
            AddRect(it.path, px(0.15f), py(0.15f), px(0.85f), py(0.85f));
            break;
        case MarkShape::Disc:
            it.fill = true;
            AddEllipse(it.path, px(0.18f), py(0.18f), px(0.82f), py(0.82f));
            break;
        case MarkShape::Ring:
            it.stroke = true;
            it.width = s * 0.1f;
            AddEllipse(it.path, px(0.18f), py(0.18f), px(0.82f), py(0.82f));
            break;
        case MarkShape::Dash:
        default:
            it.stroke = true;
            it.width = s * 0.12f;
            it.path.push_back({'M', {px(0.18f), py(0.5f)}});
            it.path.push_back({'L', {px(0.82f), py(0.5f)}});
            break;
        }
        items.push_back(std::move(it));
        break;
    }
    case Kind::Shape: {
        if (e.shape == ShapeKind::Ellipse)
            AddEllipse(it.path, l, t, r, b);
        else
            AddRect(it.path, l, t, r, b);
        it.fill = e.filled;
        it.fillColor = e.fill;
        it.stroke = e.stroked && e.lineWidth > 0;
        it.width = e.lineWidth;
        it.round = e.shape == ShapeKind::Ellipse;
        it.multiply = e.multiply;
        items.push_back(std::move(it));
        break;
    }
    case Kind::Line:
        it.stroke = true;
        it.width = e.lineWidth;
        it.path.push_back({'M', {e.x, e.y}});
        it.path.push_back({'L', {e.x + e.w, e.y + e.h}});
        it.multiply = e.multiply;
        items.push_back(std::move(it));
        break;
    case Kind::Ink: {
        it.stroke = true;
        it.width = std::max(0.3f, e.inkWidth * h);
        for (const auto& s : e.strokes) {
            std::vector<Pt> pts;
            pts.reserve(s.size());
            for (const auto& q : s)
                pts.push_back({px(q.x), py(q.y)});
            SmoothStroke(it.path, pts);
        }
        it.multiply = e.multiply;
        items.push_back(std::move(it));
        break;
    }
    default:
        break;
    }
    return items;
}

// ---- Document ----

Element* Document::Find(uint32_t id) {
    for (auto& e : elements)
        if (e.id == id)
            return &e;
    return nullptr;
}
const Element* Document::Find(uint32_t id) const {
    for (const auto& e : elements)
        if (e.id == id)
            return &e;
    return nullptr;
}
Element& Document::Add(Element e) {
    if (e.id == 0 || Find(e.id))
        e.id = NextId();
    lastId_ = std::max(lastId_, e.id);
    elements.push_back(std::move(e));
    ++version_;
    return elements.back();
}
void Document::Remove(uint32_t id) {
    elements.erase(std::remove_if(elements.begin(), elements.end(), [&](const Element& e) { return e.id == id; }),
                   elements.end());
    ++version_;
}
void Document::Checkpoint() {
    undo_.push_back(elements);
    if (undo_.size() > 200)
        undo_.erase(undo_.begin());
    redo_.clear();
    ++version_;
}
bool Document::Undo() {
    if (undo_.empty())
        return false;
    redo_.push_back(std::move(elements));
    elements = std::move(undo_.back());
    undo_.pop_back();
    ++version_;
    return true;
}
bool Document::Redo() {
    if (redo_.empty())
        return false;
    undo_.push_back(std::move(elements));
    elements = std::move(redo_.back());
    redo_.pop_back();
    ++version_;
    return true;
}

// ---- Sérialisation ----

namespace {
std::string Hex6(uint32_t c) {
    char buf[8];
    snprintf(buf, sizeof(buf), "%06X", c & 0xFFFFFF);
    return buf;
}
uint32_t ParseHex6(const std::string& s, uint32_t def) {
    if (s.empty())
        return def;
    return uint32_t(strtoul(s.c_str(), nullptr, 16)) & 0xFFFFFF;
}
const char* kKinds[] = {"text", "mark", "shape", "line", "ink", "image"};
} // namespace

json::Value ToJson(const Element& e) {
    using json::Value;
    Value v = Value::Obj();
    v.Add("kind", Value::Str(kKinds[int(e.kind)]));
    v.Add("page", Value::Num(e.page));
    v.Add("x", Value::Num(e.x));
    v.Add("y", Value::Num(e.y));
    v.Add("w", Value::Num(e.w));
    v.Add("h", Value::Num(e.h));
    v.Add("color", Value::Str(Hex6(e.color)));
    if (e.opacity != 1.f)
        v.Add("opacity", Value::Num(e.opacity));
    if (!e.role.empty())
        v.Add("role", Value::Str(e.role));
    switch (e.kind) {
    case Kind::Text:
        v.Add("text", Value::Str(json::Utf8(e.text)));
        v.Add("font", Value::Str(json::Utf8(e.font)));
        v.Add("size", Value::Num(e.size));
        v.Add("bold", Value::Bool(e.bold));
        v.Add("italic", Value::Bool(e.italic));
        v.Add("underline", Value::Bool(e.underline));
        v.Add("strike", Value::Bool(e.strike));
        v.Add("align", Value::Num(e.align));
        v.Add("spacing", Value::Num(e.spacing));
        v.Add("leading", Value::Num(e.leading));
        v.Add("autoWidth", Value::Bool(e.autoWidth));
        v.Add("hasFill", Value::Bool(e.hasFill));
        v.Add("fill", Value::Str(Hex6(e.fill)));
        break;
    case Kind::Mark:
        v.Add("mark", Value::Num(int(e.mark)));
        break;
    case Kind::Shape:
    case Kind::Line:
        v.Add("shape", Value::Num(int(e.shape)));
        v.Add("stroked", Value::Bool(e.stroked));
        v.Add("filled", Value::Bool(e.filled));
        v.Add("fill", Value::Str(Hex6(e.fill)));
        v.Add("lineWidth", Value::Num(e.lineWidth));
        v.Add("multiply", Value::Bool(e.multiply));
        break;
    case Kind::Ink: {
        v.Add("inkWidth", Value::Num(e.inkWidth));
        Value strokes = Value::Arr();
        for (const auto& s : e.strokes) {
            Value pts = Value::Arr();
            for (const auto& p : s) {
                pts.arr.push_back(Value::Num(std::round(p.x * 10000) / 10000));
                pts.arr.push_back(Value::Num(std::round(p.y * 10000) / 10000));
            }
            strokes.arr.push_back(std::move(pts));
        }
        v.Add("strokes", std::move(strokes));
        break;
    }
    case Kind::Image:
        if (e.image)
            v.Add("data", Value::Str(json::Base64(e.image->encoded)));
        break;
    }
    return v;
}

bool FromJson(const json::Value& v, Element& e) {
    if (v.t != json::Value::T::Obj)
        return false;
    std::string kind = v.StrOr("kind");
    int k = -1;
    for (int i = 0; i < 6; ++i)
        if (kind == kKinds[i])
            k = i;
    if (k < 0)
        return false;
    e = Element();
    e.kind = Kind(k);
    e.page = int(v.NumOr("page", 0));
    e.x = float(v.NumOr("x", 0));
    e.y = float(v.NumOr("y", 0));
    e.w = float(v.NumOr("w", 10));
    e.h = float(v.NumOr("h", 10));
    e.color = ParseHex6(v.StrOr("color"), 0);
    e.opacity = float(v.NumOr("opacity", 1));
    e.role = v.StrOr("role");
    switch (e.kind) {
    case Kind::Text:
        e.text = json::Wide(v.StrOr("text"));
        e.font = json::Wide(v.StrOr("font", "Arial"));
        e.size = float(v.NumOr("size", 11));
        e.bold = v.BoolOr("bold", false);
        e.italic = v.BoolOr("italic", false);
        e.underline = v.BoolOr("underline", false);
        e.strike = v.BoolOr("strike", false);
        e.align = int(v.NumOr("align", 0));
        e.spacing = float(v.NumOr("spacing", 0));
        e.leading = float(v.NumOr("leading", 1));
        e.autoWidth = v.BoolOr("autoWidth", true);
        e.hasFill = v.BoolOr("hasFill", false);
        e.fill = ParseHex6(v.StrOr("fill"), 0xFFFFFF);
        break;
    case Kind::Mark:
        e.mark = MarkShape(std::clamp(int(v.NumOr("mark", 0)), 0, int(MarkShape::Count) - 1));
        break;
    case Kind::Shape:
    case Kind::Line:
        e.shape = ShapeKind(int(v.NumOr("shape", 0)) ? 1 : 0);
        e.stroked = v.BoolOr("stroked", true);
        e.filled = v.BoolOr("filled", false);
        e.fill = ParseHex6(v.StrOr("fill"), 0xFFFFFF);
        e.lineWidth = float(v.NumOr("lineWidth", 1.5));
        e.multiply = v.BoolOr("multiply", false);
        break;
    case Kind::Ink:
        e.inkWidth = float(v.NumOr("inkWidth", 0.035));
        if (const auto* strokes = v.Get("strokes"))
            for (const auto& s : strokes->arr) {
                std::vector<Pt> pts;
                for (size_t i = 0; i + 1 < s.arr.size(); i += 2)
                    pts.push_back({float(s.arr[i].n), float(s.arr[i + 1].n)});
                e.strokes.push_back(std::move(pts));
            }
        break;
    case Kind::Image:
        e.image = DecodeImage(json::Unbase64(v.StrOr("data")));
        if (!e.image)
            return false;
        break;
    }
    return true;
}

std::string SaveProject(const std::vector<Element>& elements) {
    json::Value root = json::Value::Obj();
    root.Add("app", json::Value::Str("Encre"));
    root.Add("version", json::Value::Num(1));
    json::Value arr = json::Value::Arr();
    for (const auto& e : elements)
        arr.arr.push_back(ToJson(e));
    root.Add("elements", std::move(arr));
    return json::Dump(root);
}

bool LoadProject(std::string_view text, std::vector<Element>& elements) {
    json::Value root;
    if (!json::Parse(text, root) || root.StrOr("app") != "Encre")
        return false;
    const json::Value* arr = root.Get("elements");
    if (!arr)
        return false;
    elements.clear();
    for (const auto& v : arr->arr) {
        Element e;
        if (FromJson(v, e))
            elements.push_back(std::move(e));
    }
    return true;
}

std::shared_ptr<ImageData> DecodeImage(std::string encoded) {
    if (encoded.size() < 8)
        return nullptr;
    ComPtr<IWICImagingFactory> wic;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))))
        return nullptr;
    ComPtr<IStream> stream;
    stream.Attach(SHCreateMemStream(reinterpret_cast<const BYTE*>(encoded.data()), UINT(encoded.size())));
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICFormatConverter> conv;
    if (!stream || FAILED(wic->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &decoder)) ||
        FAILED(decoder->GetFrame(0, &frame)) || FAILED(wic->CreateFormatConverter(&conv)) ||
        FAILED(conv->Initialize(frame.Get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0,
                                WICBitmapPaletteTypeCustom)))
        return nullptr;
    auto img = std::make_shared<ImageData>();
    UINT w = 0, h = 0;
    conv->GetSize(&w, &h);
    if (w == 0 || h == 0 || w > 12000 || h > 12000)
        return nullptr;
    GUID fmt{};
    decoder->GetContainerFormat(&fmt);
    img->jpeg = fmt == GUID_ContainerFormatJpeg;
    img->w = int(w);
    img->h = int(h);
    img->bgra.resize(size_t(w) * h * 4);
    if (FAILED(conv->CopyPixels(nullptr, w * 4, UINT(img->bgra.size()), img->bgra.data())))
        return nullptr;
    for (size_t i = 3; i < img->bgra.size(); i += 4)
        if (img->bgra[i] != 255) {
            img->alpha = true;
            break;
        }
    // Un JPEG CMJN ne passe pas tel quel dans un PDF RVB : on le réencodera.
    if (img->jpeg) {
        WICPixelFormatGUID pf{};
        frame->GetPixelFormat(&pf);
        if (pf == GUID_WICPixelFormat32bppCMYK)
            img->jpeg = false;
    }
    img->encoded = std::move(encoded);
    return img;
}

std::string EncodePng(int w, int h, const std::vector<uint8_t>& bgra) {
    std::string out;
    ComPtr<IWICImagingFactory> wic;
    ComPtr<IStream> stream;
    ComPtr<IWICBitmapEncoder> enc;
    ComPtr<IWICBitmapFrameEncode> frame;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) ||
        FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &stream)) ||
        FAILED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc)) ||
        FAILED(enc->Initialize(stream.Get(), WICBitmapEncoderNoCache)) || FAILED(enc->CreateNewFrame(&frame, nullptr)) ||
        FAILED(frame->Initialize(nullptr)) || FAILED(frame->SetSize(UINT(w), UINT(h))))
        return out;
    WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
    frame->SetPixelFormat(&fmt);
    if (FAILED(frame->WritePixels(UINT(h), UINT(w * 4), UINT(bgra.size()), const_cast<BYTE*>(bgra.data()))) ||
        FAILED(frame->Commit()) || FAILED(enc->Commit()))
        return out;
    STATSTG st{};
    stream->Stat(&st, STATFLAG_NONAME);
    LARGE_INTEGER zero{};
    stream->Seek(zero, STREAM_SEEK_SET, nullptr);
    out.resize(size_t(st.cbSize.QuadPart));
    ULONG read = 0;
    stream->Read(out.data(), ULONG(out.size()), &read);
    out.resize(read);
    return out;
}

} // namespace encre
