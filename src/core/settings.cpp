#include "core/settings.h"

#include <shlobj.h>

#include <algorithm>

namespace encre {

std::wstring AppDataDir() {
    PWSTR path = nullptr;
    std::wstring dir;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &path))) {
        dir = std::wstring(path) + L"\\Encre";
        CoTaskMemFree(path);
        CreateDirectoryW(dir.c_str(), nullptr);
    }
    return dir;
}

bool ReadFileBytes(const std::wstring& path, std::string& out) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE)
        return false;
    LARGE_INTEGER size{};
    bool ok = GetFileSizeEx(f, &size) && size.QuadPart < (1LL << 31);
    if (ok) {
        out.resize(size_t(size.QuadPart));
        DWORD read = 0;
        size_t done = 0;
        while (ok && done < out.size()) {
            DWORD chunk = DWORD(std::min<size_t>(out.size() - done, 1 << 24));
            ok = ReadFile(f, out.data() + done, chunk, &read, nullptr) && read > 0;
            done += read;
        }
    }
    CloseHandle(f);
    return ok;
}

bool WriteFileAtomic(const std::wstring& path, const std::string& bytes) {
    std::wstring tmp = path + L".encre-tmp";
    HANDLE f = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE)
        return false;
    size_t done = 0;
    bool ok = true;
    while (ok && done < bytes.size()) {
        DWORD chunk = DWORD(std::min<size_t>(bytes.size() - done, 1 << 24)), written = 0;
        ok = WriteFile(f, bytes.data() + done, chunk, &written, nullptr) && written == chunk;
        done += written;
    }
    ok = ok && FlushFileBuffers(f);
    CloseHandle(f);
    if (!ok || !MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmp.c_str());
        return false;
    }
    return true;
}

namespace {
std::string Hex(uint32_t c) {
    char b[8];
    snprintf(b, sizeof(b), "%06X", c & 0xFFFFFF);
    return b;
}
uint32_t FromHex(const std::string& s, uint32_t def) {
    return s.empty() ? def : uint32_t(strtoul(s.c_str(), nullptr, 16)) & 0xFFFFFF;
}
} // namespace

Settings LoadSettings() {
    Settings s;
    s.text.kind = Kind::Text;
    std::string bytes;
    json::Value v;
    if (!ReadFileBytes(AppDataDir() + L"\\settings.json", bytes) || !json::Parse(bytes, v))
        return s;
    if (const json::Value* t = v.Get("text")) {
        Element e;
        if (FromJson(*t, e) && e.kind == Kind::Text) {
            e.text.clear();
            s.text = e;
        }
    }
    s.mark = MarkShape(std::clamp(int(v.NumOr("mark", 0)), 0, int(MarkShape::Count) - 1));
    s.markSize = float(std::clamp(v.NumOr("markSize", 11), 4.0, 72.0));
    s.markColor = FromHex(v.StrOr("markColor"), s.markColor);
    s.inkColor = FromHex(v.StrOr("inkColor"), s.inkColor);
    s.shapeColor = FromHex(v.StrOr("shapeColor"), s.shapeColor);
    s.penColor = FromHex(v.StrOr("penColor"), s.penColor);
    s.lineWidth = float(v.NumOr("lineWidth", 1.5));
    s.penWidth = float(v.NumOr("penWidth", 1.2));
    s.snap = v.BoolOr("snap", true);
    s.panel = v.BoolOr("panel", true);
    if (const json::Value* r = v.Get("recent"))
        for (const auto& item : r->arr)
            if (item.t == json::Value::T::Str && s.recent.size() < 8)
                s.recent.push_back(json::Wide(item.s));
    if (const json::Value* w = v.Get("window"); w && w->arr.size() == 4)
        s.window = {LONG(w->arr[0].n), LONG(w->arr[1].n), LONG(w->arr[2].n), LONG(w->arr[3].n)};
    s.maximized = v.BoolOr("maximized", false);
    return s;
}

void SaveSettings(const Settings& s) {
    using json::Value;
    Value v = Value::Obj();
    Element t = s.text;
    t.text.clear();
    v.Add("text", ToJson(t));
    v.Add("mark", Value::Num(int(s.mark)));
    v.Add("markSize", Value::Num(s.markSize));
    v.Add("markColor", Value::Str(Hex(s.markColor)));
    v.Add("inkColor", Value::Str(Hex(s.inkColor)));
    v.Add("shapeColor", Value::Str(Hex(s.shapeColor)));
    v.Add("penColor", Value::Str(Hex(s.penColor)));
    v.Add("lineWidth", Value::Num(s.lineWidth));
    v.Add("penWidth", Value::Num(s.penWidth));
    v.Add("snap", Value::Bool(s.snap));
    v.Add("panel", Value::Bool(s.panel));
    Value r = Value::Arr();
    for (const auto& p : s.recent)
        r.arr.push_back(Value::Str(json::Utf8(p)));
    v.Add("recent", std::move(r));
    Value w = Value::Arr();
    for (LONG n : {s.window.left, s.window.top, s.window.right, s.window.bottom})
        w.arr.push_back(Value::Num(n));
    v.Add("window", std::move(w));
    v.Add("maximized", Value::Bool(s.maximized));
    WriteFileAtomic(AppDataDir() + L"\\settings.json", json::Dump(v));
}

std::vector<SavedSignature> LoadSignatures() {
    std::vector<SavedSignature> list;
    std::string bytes;
    json::Value v;
    if (!ReadFileBytes(AppDataDir() + L"\\signatures.json", bytes) || !json::Parse(bytes, v))
        return list;
    for (const auto& item : v.arr) {
        SavedSignature s;
        s.role = item.StrOr("role", "signature");
        if (const json::Value* e = item.Get("element"); e && FromJson(*e, s.element))
            list.push_back(std::move(s));
    }
    return list;
}

void SaveSignatures(const std::vector<SavedSignature>& list) {
    json::Value v = json::Value::Arr();
    for (const auto& s : list) {
        json::Value item = json::Value::Obj();
        item.Add("role", json::Value::Str(s.role));
        item.Add("element", ToJson(s.element));
        v.arr.push_back(std::move(item));
    }
    WriteFileAtomic(AppDataDir() + L"\\signatures.json", json::Dump(v));
}

} // namespace encre
