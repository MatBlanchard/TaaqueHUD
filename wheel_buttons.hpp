#pragma once

#ifndef DIRECTINPUT_VERSION
#define DIRECTINPUT_VERSION 0x0800
#endif

#include <windows.h>
#include <dinput.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

struct WheelButton {
    std::wstring deviceId, deviceName;
    unsigned index = 0;
    bool rising = false;
    bool held = true;
};

namespace wheelButtonsDetail {

class DirectInputButtons {
    using Input = Microsoft::WRL::ComPtr<IDirectInput8W>;
    using Controller = Microsoft::WRL::ComPtr<IDirectInputDevice8W>;

    struct Device {
        GUID id{};
        std::wstring profileId, name;
        Controller controller;
        std::array<BYTE, 128> buttons{};
        ULONGLONG retryAt = 0;
        bool seen = false, sampleValid = false, buffered = false;
    };

    static constexpr DWORD bufferSize = 128;

    HWND owner_ = nullptr;
    Input input_;
    std::vector<Device> devices_;
    std::vector<WheelButton> pressed_;
    ULONGLONG nextScan_ = 0;

    static BOOL CALLBACK collectDevice(const DIDEVICEINSTANCEW* info, void* context) {
        auto& self = *static_cast<DirectInputButtons*>(context);
        const auto known = std::find_if(self.devices_.begin(), self.devices_.end(), [&](const Device& device) {
            return IsEqualGUID(device.id, info->guidInstance);
        });
        if (known != self.devices_.end()) {
            known->seen = true;
            return DIENUM_CONTINUE;
        }

        Device device;
        if (FAILED(self.input_->CreateDevice(info->guidInstance, device.controller.GetAddressOf(), nullptr))) {
            return DIENUM_CONTINUE;
        }
        DIDEVCAPS capabilities{};
        capabilities.dwSize = sizeof(capabilities);
        if (SUCCEEDED(device.controller->GetCapabilities(&capabilities)) && capabilities.dwButtons == 0) {
            return DIENUM_CONTINUE;
        }
        if (FAILED(device.controller->SetDataFormat(&c_dfDIJoystick2)) ||
            FAILED(device.controller->SetCooperativeLevel(self.owner_, DISCL_BACKGROUND | DISCL_NONEXCLUSIVE))) {
            return DIENUM_CONTINUE;
        }

        wchar_t id[39]{};
        if (!StringFromGUID2(info->guidInstance, id, static_cast<int>(sizeof(id) / sizeof(*id)))) return DIENUM_CONTINUE;
        device.id = info->guidInstance;
        device.profileId = id;
        device.name = info->tszProductName[0] ? info->tszProductName : info->tszInstanceName;
        if (device.name.empty()) device.name = L"Contrôleur";
        DIPROPDWORD buffer{{sizeof(DIPROPDWORD), sizeof(DIPROPHEADER), 0, DIPH_DEVICE}, bufferSize};
        device.buffered = SUCCEEDED(device.controller->SetProperty(DIPROP_BUFFERSIZE, &buffer.diph));
        device.seen = true;
        self.devices_.push_back(std::move(device));
        return DIENUM_CONTINUE;
    }

    void scan(ULONGLONG now) {
        nextScan_ = now + 2000;
        if (!input_) {
            const auto create = DirectInput8Create(GetModuleHandleW(nullptr), DIRECTINPUT_VERSION, IID_IDirectInput8W,
                reinterpret_cast<void**>(input_.GetAddressOf()), nullptr);
            if (FAILED(create)) return;
        }

        for (auto& device : devices_) device.seen = false;
        if (FAILED(input_->EnumDevices(DI8DEVCLASS_GAMECTRL, collectDevice, this, DIEDFL_ATTACHEDONLY))) return;
        devices_.erase(std::remove_if(devices_.begin(), devices_.end(), [](Device& device) {
            if (device.seen) return false;
            device.controller->Unacquire();
            return true;
        }), devices_.end());
    }

    static bool readState(Device& device, DIJOYSTATE2& state) {
        return SUCCEEDED(device.controller->Poll()) && SUCCEEDED(device.controller->GetDeviceState(sizeof(state), &state));
    }

    static bool readButtonEdges(Device& device, std::array<bool, 128>& edges) {
        if (!device.buffered) return false;
        if (!device.sampleValid) {
            DWORD count = INFINITE;
            device.controller->GetDeviceData(sizeof(DIDEVICEOBJECTDATA), nullptr, &count, 0);
            return false;
        }

        std::array<DIDEVICEOBJECTDATA, bufferSize> events{};
        DWORD count = bufferSize;
        const auto result = device.controller->GetDeviceData(sizeof(DIDEVICEOBJECTDATA), events.data(), &count, 0);
        if (result == DI_BUFFEROVERFLOW) return true;
        if (FAILED(result)) return false;

        constexpr DWORD buttonStart = static_cast<DWORD>(offsetof(DIJOYSTATE2, rgbButtons));
        const DWORD now = GetTickCount();
        for (DWORD i = 0; i < count; ++i) {
            const auto& event = events[i];
            if (event.dwOfs < buttonStart || event.dwOfs >= buttonStart + edges.size() ||
                now - event.dwTimeStamp > 250) continue;
            if (event.dwData & 0x80) edges[event.dwOfs - buttonStart] = true;
        }
        return true;
    }

    void pollDevice(Device& device, ULONGLONG now) {
        if (now < device.retryAt) return;
        DIJOYSTATE2 state{};
        if (!readState(device, state)) {
            device.sampleValid = false;
            if (FAILED(device.controller->Acquire()) || !readState(device, state)) {
                device.retryAt = now + 250;
                return;
            }
        }

        std::array<bool, 128> edges{};
        const bool buffered = readButtonEdges(device, edges);
        for (unsigned index = 0; index < device.buttons.size(); ++index) {
            const BYTE previous = device.buttons[index];
            const BYTE current = state.rgbButtons[index];
            device.buttons[index] = current;
            const bool held = (current & 0x80) != 0;
            const bool rising = buffered ? edges[index] : (held && device.sampleValid && !(previous & 0x80));
            if (held || rising) {
                pressed_.push_back({device.profileId, device.name, index, rising, held});
            }
        }
        // A held button after initial acquisition or a reconnect has no known press edge.
        device.sampleValid = true;
    }

public:
    DirectInputButtons() = default;
    DirectInputButtons(const DirectInputButtons&) = delete;
    DirectInputButtons& operator=(const DirectInputButtons&) = delete;
    ~DirectInputButtons() { close(); }

    void close() {
        for (auto& device : devices_) device.controller->Unacquire();
        devices_.clear();
        pressed_.clear();
        input_.Reset();
        owner_ = nullptr;
        nextScan_ = 0;
    }

    const std::vector<WheelButton>& poll(HWND owner) {
        if (owner_ != owner) {
            close();
            owner_ = owner;
        }
        pressed_.clear();
        if (!owner_) return pressed_;

        const auto now = GetTickCount64();
        if (now >= nextScan_) scan(now);
        for (auto& device : devices_) pollDevice(device, now);
        return pressed_;
    }
};

} // namespace wheelButtonsDetail

class WheelButtons {
    static constexpr DWORD pollInterval = 20;
    static constexpr ULONGLONG sampleLifetime = 250;
    static constexpr std::size_t sampleLimit = 16;

    struct Sample {
        ULONGLONG time;
        std::vector<WheelButton> buttons;
    };

    struct Request {
        HWND owner = nullptr;
        ULONGLONG generation = 0;
        bool stopping = false;
    };

    struct State {
        const HANDLE changed = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        std::mutex mutex;
        Request request;
        std::deque<Sample> samples;
        std::atomic<ULONGLONG> nativeSince{0};

        ~State() { if (changed) CloseHandle(changed); }
    };

    struct DriverCall {
        std::atomic<ULONGLONG>& since;
        explicit DriverCall(State& state) : since(state.nativeSince) {
            since.store((std::max)(1ULL, GetTickCount64()), std::memory_order_relaxed);
        }
        ~DriverCall() { since.store(0, std::memory_order_relaxed); }
    };

    std::shared_ptr<State> state_;
    std::vector<WheelButton> pressed_;
    ULONGLONG latestAt_ = 0;
    bool startFailed_ = false;

    static void run(std::shared_ptr<State> state) {
        // DirectInput requires a top-level window to outlive its active devices.
        const HWND window = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", L"", WS_POPUP,
            0, 0, 0, 0, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        if (!window) return;
        wheelButtonsDetail::DirectInputButtons input;
        Request active;
        for (;;) {
            Request requested;
            {
                const std::lock_guard lock(state->mutex);
                requested = state->request;
            }
            if (requested.stopping) break;
            if (requested.generation != active.generation) {
                if (active.owner) {
                    const DriverCall operation(*state);
                    input.close();
                    active.owner = nullptr;
                    continue;
                }
                active = requested;
            }
            if (active.owner) {
                Sample sample;
                {
                    const DriverCall operation(*state);
                    sample.buttons = input.poll(window);
                }
                sample.time = GetTickCount64();
                const std::lock_guard lock(state->mutex);
                if (state->request.generation == active.generation) {
                    if (state->samples.size() == sampleLimit) state->samples.pop_front();
                    state->samples.push_back(std::move(sample));
                }
            }

            const auto result = MsgWaitForMultipleObjectsEx(1, &state->changed, active.owner ? pollInterval : INFINITE,
                                                            QS_ALLINPUT, MWMO_INPUTAVAILABLE);
            if (result == WAIT_FAILED) break;
            MSG message{};
            for (int count = 0; count < 32 && PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE); ++count) {
                if (message.message == WM_QUIT) {
                    const std::lock_guard lock(state->mutex);
                    state->request.stopping = true;
                    break;
                }
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
        }
        {
            const DriverCall operation(*state);
            input.close();
        }
        DestroyWindow(window);
    }

    void start() {
        if (startFailed_) return;
        auto state = std::make_shared<State>();
        if (state->changed) {
            try {
                std::thread(run, state).detach();
                state_ = std::move(state);
                return;
            } catch (const std::system_error&) {
            }
        }
        startFailed_ = true;
    }

    void setOwner(HWND owner, bool stopping = false) {
        if (!state_) return;
        {
            const std::lock_guard lock(state_->mutex);
            auto& request = state_->request;
            if (request.owner == owner && !stopping) return;
            request = {owner, request.generation + 1, stopping};
            state_->samples.clear();
        }
        SetEvent(state_->changed);
    }

    void collect(std::deque<Sample>& samples) {
        const auto now = GetTickCount64();
        while (!samples.empty() && now - samples.front().time > sampleLifetime) samples.pop_front();
        if (samples.empty()) {
            if (now - latestAt_ > sampleLifetime) pressed_.clear();
            else {
                pressed_.erase(std::remove_if(pressed_.begin(), pressed_.end(), [](const WheelButton& button) {
                    return !button.held;
                }), pressed_.end());
                for (auto& button : pressed_) button.rising = false;
            }
            return;
        }

        latestAt_ = samples.back().time;
        pressed_ = std::move(samples.back().buttons);
        samples.pop_back();
        for (auto& sample : samples) {
            for (auto& button : sample.buttons) {
                if (!button.rising) continue;
                const auto known = std::find_if(pressed_.begin(), pressed_.end(), [&button](const WheelButton& other) {
                    return other.index == button.index && other.deviceId == button.deviceId;
                });
                if (known == pressed_.end()) {
                    button.held = false;
                    pressed_.push_back(std::move(button));
                } else {
                    known->rising = true;
                }
            }
        }
    }

public:
    WheelButtons() = default;
    WheelButtons(const WheelButtons&) = delete;
    WheelButtons& operator=(const WheelButtons&) = delete;

    // The worker retains its state if driver cleanup takes longer than the HUD lifetime.
    ~WheelButtons() { setOwner(nullptr, true); }

    void close() {
        pressed_.clear();
        latestAt_ = 0;
        setOwner(nullptr);
    }

    ULONGLONG pollingSince() const {
        return state_ ? state_->nativeSince.load(std::memory_order_relaxed) : 0;
    }

    const std::vector<WheelButton>& poll(HWND owner) {
        if (!owner) {
            close();
            return pressed_;
        }
        if (!state_) start();
        if (!state_) return pressed_;

        std::deque<Sample> samples;
        bool changedOwner = false;
        {
            const std::lock_guard lock(state_->mutex);
            if (state_->request.owner == owner) {
                samples.swap(state_->samples);
            } else {
                changedOwner = true;
            }
        }
        if (changedOwner) {
            pressed_.clear();
            latestAt_ = 0;
            setOwner(owner);
        } else {
            collect(samples);
        }
        return pressed_;
    }
};
