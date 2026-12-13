#include "core/pdfview.h"

#include <shcore.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <future>

#include <winrt/Windows.Data.Pdf.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.Storage.Streams.h>

namespace encre {

using Microsoft::WRL::ComPtr;
using namespace winrt::Windows::Data::Pdf;
using namespace winrt::Windows::Storage::Streams;
using winrt::Windows::Graphics::Imaging::BitmapEncoder;

namespace {
// Dimensions réelles d'un JPEG (segment SOF).
bool JpegSize(const std::string& j, int& w, int& h) {
    for (size_t i = 2; i + 8 < j.size();) {
        if (uint8_t(j[i]) != 0xFF) {
            ++i;
            continue;
        }
        uint8_t m = uint8_t(j[i + 1]);
        if (m >= 0xC0 && m <= 0xC3) {
            h = (uint8_t(j[i + 5]) << 8) | uint8_t(j[i + 6]);
            w = (uint8_t(j[i + 7]) << 8) | uint8_t(j[i + 8]);
            return w > 0 && h > 0;
        }
        if (m == 0xD8 || m == 0x01 || (m >= 0xD0 && m <= 0xD7)) {
            i += 2;
            continue;
        }
        i += 2 + ((uint8_t(j[i + 2]) << 8) | uint8_t(j[i + 3]));
    }
    return false;
}
} // namespace

struct PdfView::Impl {
    PdfDocument doc{nullptr};
    ComPtr<IWICImagingFactory> wic;
    int docId = 0;
    double scale = 1; // Windows applique l'échelle d'affichage à la taille demandée : on la compense

    InMemoryRandomAccessStream Render(int page, int width, bool jpeg, int& w, int& h) {
        auto p = doc.GetPage(uint32_t(page));
        auto size = p.Size();
        w = std::max(1, width);
        h = std::max(1, int(double(size.Height) / std::max(1.0, double(size.Width)) * w + 0.5));
        PdfPageRenderOptions opt;
        opt.DestinationWidth(uint32_t(std::max(1.0, w / scale)));
        opt.DestinationHeight(uint32_t(std::max(1.0, h / scale)));
        opt.BitmapEncoderId(jpeg ? BitmapEncoder::JpegEncoderId() : BitmapEncoder::BmpEncoderId());
        InMemoryRandomAccessStream stream;
        p.RenderToStreamAsync(stream, opt).get();
        stream.Seek(0);
        return stream;
    }

    bool Pixels(int page, int width, RenderResult& out) {
        int w, h;
        auto stream = Render(page, width, false, w, h);
        ComPtr<IStream> is;
        if (FAILED(CreateStreamOverRandomAccessStream(winrt::get_unknown(stream), IID_PPV_ARGS(&is))))
            return false;
        if (!wic && FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))))
            return false;
        ComPtr<IWICBitmapDecoder> dec;
        ComPtr<IWICBitmapFrameDecode> frame;
        ComPtr<IWICFormatConverter> conv;
        if (FAILED(wic->CreateDecoderFromStream(is.Get(), nullptr, WICDecodeMetadataCacheOnLoad, &dec)) ||
            FAILED(dec->GetFrame(0, &frame)) || FAILED(wic->CreateFormatConverter(&conv)) ||
            FAILED(conv->Initialize(frame.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0,
                                    WICBitmapPaletteTypeCustom)))
            return false;
        UINT cw = 0, ch = 0;
        conv->GetSize(&cw, &ch);
        out.page = page;
        out.w = int(cw);
        out.h = int(ch);
        out.bgra.resize(size_t(cw) * ch * 4);
        return SUCCEEDED(conv->CopyPixels(nullptr, cw * 4, UINT(out.bgra.size()), out.bgra.data()));
    }
};

PdfView::PdfView() : impl_(std::make_unique<Impl>()) {
    thread_ = std::thread([this] { Run(); });
}

PdfView::~PdfView() {
    {
        std::lock_guard lock(mu_);
        stop_ = true;
    }
    cv_.notify_all();
    if (thread_.joinable())
        thread_.join();
}

void PdfView::Run() {
    winrt::init_apartment(winrt::apartment_type::multi_threaded);
    for (;;) {
        std::function<void()> task;
        std::pair<int, int> req{-1, 0};
        int doc = 0;
        {
            std::unique_lock lock(mu_);
            cv_.wait(lock, [&] { return stop_ || !tasks_.empty() || !requests_.empty(); });
            if (stop_)
                break;
            if (!tasks_.empty()) {
                task = std::move(tasks_.front());
                tasks_.pop_front();
            } else {
                req = requests_.back(); // la plus récente d'abord : ce que l'on regarde maintenant
                requests_.pop_back();
                doc = docId_;
            }
        }
        if (task) {
            task();
            continue;
        }
        RenderResult r;
        bool ok = false;
        try {
            if (impl_->doc && doc == impl_->docId)
                ok = impl_->Pixels(req.first, req.second, r);
        } catch (...) {
            ok = false;
        }
        if (ok) {
            r.doc = doc;
            {
                std::lock_guard lock(mu_);
                results_.push_back(std::move(r));
            }
            if (hwnd_)
                PostMessageW(hwnd_, msg_, 0, 0);
        }
    }
    impl_->doc = nullptr;
    impl_->wic.Reset();
    winrt::uninit_apartment();
}

void PdfView::Post(std::function<void()> task) {
    std::promise<void> done;
    auto fut = done.get_future();
    {
        std::lock_guard lock(mu_);
        tasks_.push_back([&] {
            try {
                task();
            } catch (...) {
            }
            done.set_value();
        });
    }
    cv_.notify_all();
    fut.wait();
}

bool PdfView::Open(const std::string& bytes, const std::wstring& password, std::wstring& error, bool& needPassword) {
    needPassword = false;
    Cancel();
    bool ok = false;
    std::vector<PageSize> sizes;
    int id = docId_ + 1;
    Post([&] {
        impl_->doc = nullptr;
        try {
            InMemoryRandomAccessStream stream;
            DataWriter writer(stream);
            writer.WriteBytes(winrt::array_view<const uint8_t>(reinterpret_cast<const uint8_t*>(bytes.data()),
                                                               reinterpret_cast<const uint8_t*>(bytes.data()) + bytes.size()));
            writer.StoreAsync().get();
            writer.DetachStream();
            stream.Seek(0);
            PdfDocument doc = password.empty() ? PdfDocument::LoadFromStreamAsync(stream).get()
                                               : PdfDocument::LoadFromStreamAsync(stream, password).get();
            for (uint32_t i = 0; i < doc.PageCount(); ++i) {
                auto s = doc.GetPage(i).Size();
                sizes.push_back({float(s.Width) * 0.75f, float(s.Height) * 0.75f});
            }
            impl_->doc = doc;
            impl_->docId = id;
            impl_->scale = 1;
            RenderResult probe;
            if (doc.PageCount() > 0 && impl_->Pixels(0, 200, probe) && probe.w > 0)
                impl_->scale = probe.w / 200.0;
            ok = !sizes.empty();
            if (!ok)
                error = L"Ce PDF ne contient aucune page.";
        } catch (const winrt::hresult_error& e) {
            if (e.code() == HRESULT_FROM_WIN32(ERROR_WRONG_PASSWORD) || e.code() == HRESULT_FROM_WIN32(ERROR_INVALID_PASSWORD)) {
                needPassword = true;
                error = password.empty() ? L"Ce PDF est protégé par un mot de passe." : L"Mot de passe incorrect.";
            } else {
                error = L"Windows ne parvient pas à lire ce PDF (" + std::wstring(e.message().c_str()) + L").";
            }
        }
    });
    if (ok) {
        std::lock_guard lock(mu_);
        docId_ = id;
        sizes_ = std::move(sizes);
        results_.clear();
    }
    return ok;
}

void PdfView::Close() {
    Cancel();
    Post([&] { impl_->doc = nullptr; });
    std::lock_guard lock(mu_);
    ++docId_;
    sizes_.clear();
    results_.clear();
}

void PdfView::Request(int page, int width) {
    {
        std::lock_guard lock(mu_);
        for (auto it = requests_.begin(); it != requests_.end(); ++it)
            if (it->first == page) {
                requests_.erase(it);
                break;
            }
        requests_.push_back({page, width});
    }
    cv_.notify_all();
}

void PdfView::Cancel() {
    std::lock_guard lock(mu_);
    requests_.clear();
}

bool PdfView::Take(RenderResult& out) {
    std::lock_guard lock(mu_);
    while (!results_.empty()) {
        out = std::move(results_.front());
        results_.pop_front();
        if (out.doc == docId_)
            return true;
    }
    return false;
}

bool PdfView::RenderJpeg(int page, int width, std::string& jpeg, int& w, int& h) {
    bool ok = false;
    Post([&] {
        if (!impl_->doc)
            return;
        auto stream = impl_->Render(page, width, true, w, h);
        auto size = uint32_t(stream.Size());
        DataReader reader(stream.GetInputStreamAt(0));
        reader.LoadAsync(size).get();
        jpeg.resize(size);
        reader.ReadBytes(winrt::array_view<uint8_t>(reinterpret_cast<uint8_t*>(jpeg.data()),
                                                    reinterpret_cast<uint8_t*>(jpeg.data()) + size));
        ok = size > 0 && JpegSize(jpeg, w, h);
    });
    return ok;
}

bool PdfView::RenderPixels(int page, int width, RenderResult& out) {
    bool ok = false;
    Post([&] {
        if (impl_->doc)
            ok = impl_->Pixels(page, width, out);
    });
    return ok;
}

} // namespace encre
