#pragma once

#include "updater.hpp"
#include <algorithm>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <wincodec.h>
#include <wrl/client.h>

class RelativeClassLogos {
    struct Bitmap {
        HBITMAP image = nullptr;
        int width = 0, height = 0;
        ~Bitmap() { if (image) DeleteObject(image); }
    };

    struct Entry {
        std::shared_ptr<const Bitmap> bitmap;
        ULONGLONG retryAfter = 0;
        bool pending = false;
    };

    struct State {
        std::mutex mutex;
        std::unordered_map<int, Entry> entries;
        std::deque<int> pending;
        bool running = false, stopping = false;
    };

    std::shared_ptr<State> state_ = std::make_shared<State>();

    static std::shared_ptr<Bitmap> decode(IWICImagingFactory* factory, std::string& bytes) {
        if (bytes.empty()) return {};
        using Microsoft::WRL::ComPtr;
        ComPtr<IWICStream> stream;
        ComPtr<IWICBitmapDecoder> decoder;
        ComPtr<IWICBitmapFrameDecode> frame;
        ComPtr<IWICFormatConverter> converter;
        UINT width{}, height{};
        if (FAILED(factory->CreateStream(stream.GetAddressOf())) ||
            FAILED(stream->InitializeFromMemory(reinterpret_cast<BYTE*>(bytes.data()), static_cast<DWORD>(bytes.size()))) ||
            FAILED(factory->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, decoder.GetAddressOf())) ||
            FAILED(decoder->GetFrame(0, frame.GetAddressOf())) || FAILED(frame->GetSize(&width, &height)) ||
            width == 0 || height == 0 || width > 256 || height > 256 ||
            FAILED(factory->CreateFormatConverter(converter.GetAddressOf())) ||
            FAILED(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone,
                                         nullptr, 0.0, WICBitmapPaletteTypeCustom))) return {};

        auto bitmap = std::make_shared<Bitmap>();
        bitmap->width = static_cast<int>(width);
        bitmap->height = static_cast<int>(height);
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(info.bmiHeader);
        info.bmiHeader.biWidth = bitmap->width;
        info.bmiHeader.biHeight = -bitmap->height;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        BYTE* pixels = nullptr;
        bitmap->image = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, reinterpret_cast<void**>(&pixels), nullptr, 0);
        if (!bitmap->image || FAILED(converter->CopyPixels(nullptr, width * 4, width * height * 4, pixels))) return {};
        return bitmap;
    }

    static void load(State& state, IWICImagingFactory* factory) {
        updater::InternetHandle session{factory ? WinHttpOpen(L"TaaqueHUD", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
            WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0) : nullptr};
        const bool online = session.value && WinHttpSetTimeouts(session.value, 1500, 1500, 1500, 1500);
        for (;;) {
            int id;
            {
                const std::lock_guard lock(state.mutex);
                if (state.stopping || state.pending.empty()) {
                    state.running = false;
                    return;
                }
                id = state.pending.front();
                state.pending.pop_front();
            }

            std::shared_ptr<Bitmap> bitmap;
            if (online) {
                const auto path = L"/cdn/apex-production/CarClass:" + std::to_wstring(id) + L":thumb.webp";
                auto bytes = updater::download(session.value, L"game.raceroomracing.com", path.c_str(), 128 * 1024);
                if (bytes) bitmap = decode(factory, *bytes);
            }

            const std::lock_guard lock(state.mutex);
            auto& entry = state.entries.at(id);
            entry.bitmap = std::move(bitmap);
            entry.retryAfter = GetTickCount64() + 300000;
            entry.pending = false;
        }
    }

    static void run(std::shared_ptr<State> state) {
        const HRESULT initialized = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (FAILED(initialized)) {
            load(*state, nullptr);
            return;
        }
        {
            Microsoft::WRL::ComPtr<IWICImagingFactory> factory;
            CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(factory.GetAddressOf()));
            load(*state, factory.Get());
        }
        CoUninitialize();
    }

    std::shared_ptr<const Bitmap> get(int classId) const {
        if (classId <= 0) return {};
        const std::lock_guard lock(state_->mutex);
        auto found = state_->entries.find(classId);
        if (found == state_->entries.end()) {
            if (state_->entries.size() >= 128) return {};
            found = state_->entries.try_emplace(classId).first;
        }
        auto& entry = found->second;
        if (entry.bitmap) return entry.bitmap;
        if (entry.pending || GetTickCount64() < entry.retryAfter) return {};

        state_->pending.push_back(classId);
        entry.pending = true;
        if (!state_->running) {
            state_->running = true;
            try {
                std::thread(run, state_).detach();
            } catch (const std::system_error&) {
                state_->pending.pop_back();
                state_->running = entry.pending = false;
                entry.retryAfter = GetTickCount64() + 300000;
            }
        }
        return {};
    }

public:
    RelativeClassLogos() = default;
    RelativeClassLogos(const RelativeClassLogos&) = delete;
    RelativeClassLogos& operator=(const RelativeClassLogos&) = delete;

    ~RelativeClassLogos() {
        const std::lock_guard lock(state_->mutex);
        state_->stopping = true;
        state_->pending.clear();
    }

    bool draw(HDC target, int classId, const RECT& area) const {
        const int roomWidth = area.right - area.left, roomHeight = area.bottom - area.top;
        if (roomWidth <= 0 || roomHeight <= 0) return false;
        const auto bitmap = get(classId);
        if (!bitmap) return false;
        const auto source = CreateCompatibleDC(target);
        if (!source) return false;
        const auto old = SelectObject(source, bitmap->image);
        const double scale = std::min(double(roomWidth) / bitmap->width, double(roomHeight) / bitmap->height);
        const int width = std::max(1, static_cast<int>(bitmap->width * scale));
        const int height = std::max(1, static_cast<int>(bitmap->height * scale));
        const bool drawn = AlphaBlend(target, area.left + (roomWidth - width) / 2, area.top + (roomHeight - height) / 2,
            width, height, source, 0, 0, bitmap->width, bitmap->height, {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA}) != FALSE;
        SelectObject(source, old);
        DeleteDC(source);
        return drawn;
    }
};
