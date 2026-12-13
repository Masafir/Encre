#pragma once
// Rendu des pages par le moteur PDF intégré à Windows (Windows.Data.Pdf), sur un fil dédié.
#include <windows.h>

#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "core/export.h"

namespace encre {

struct RenderResult {
    int page = -1;
    int doc = 0; // numéro du document (les rendus d'un document fermé sont ignorés)
    int w = 0, h = 0;
    std::vector<uint8_t> bgra;
};

class PdfView {
public:
    PdfView();
    ~PdfView();
    void SetNotify(HWND hwnd, UINT msg) {
        hwnd_ = hwnd;
        msg_ = msg;
    }

    // Ouvre un document (bloquant). needPassword passe à true si un mot de passe est requis.
    bool Open(const std::string& bytes, const std::wstring& password, std::wstring& error, bool& needPassword);
    void Close();
    int DocId() const {
        return docId_;
    }
    const std::vector<PageSize>& Sizes() const {
        return sizes_;
    }

    void Request(int page, int width); // asynchrone : WM notifié quand prêt
    void Cancel();
    bool Take(RenderResult& out);
    bool RenderJpeg(int page, int width, std::string& jpeg, int& w, int& h); // bloquant
    bool RenderPixels(int page, int width, RenderResult& out);               // bloquant

private:
    void Run();
    void Post(std::function<void()> task); // exécute sur le fil de rendu et attend

    struct Impl;
    std::unique_ptr<Impl> impl_;
    std::thread thread_;
    std::mutex mu_;
    std::condition_variable cv_;
    std::deque<std::function<void()>> tasks_;
    std::deque<std::pair<int, int>> requests_; // page, largeur
    std::deque<RenderResult> results_;
    bool stop_ = false;
    HWND hwnd_ = nullptr;
    UINT msg_ = 0;
    int docId_ = 0;
    std::vector<PageSize> sizes_;
};

} // namespace encre
