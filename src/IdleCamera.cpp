#include "IdleDetector.h"
#include "NativeCamera.h"
#include "NativeHud.h"
#include "NativeGarage.h"

#include <windows.h>
#include <Xinput.h>

#include <atomic>
#include <cstddef>
#include <cstring>
#include <cwchar>

#include "fh3game.h"
#include "fh3mod.h"

extern "C" IMAGE_DOS_HEADER __ImageBase;

namespace {
using namespace idle_camera;

constexpr auto kHudUpdate = 0xB26690;
constexpr auto kAnnaInput = 0xA01C04;
constexpr auto kPermissionFreshMs = 100;
constexpr wchar_t kSettingsSection[] = L"IdleCamera";

const FH3ModApi* api = nullptr;
FH3Mod* mod = nullptr;
const unsigned char* image = nullptr;
using HudUpdate = void (*)(void*);
HudUpdate originalHudUpdate = nullptr;
std::atomic<std::uint64_t> gameplaySeen{0};
std::atomic<bool> enabled{false};
std::atomic<bool> hideHud{true};
std::atomic<bool> garageMode{false};
bool garageAssetsAvailable = false;
std::atomic<int> delay{20};
std::atomic<DWORD> callbackThread{0};
std::atomic<bool> faulted{false};
wchar_t iniPath[MAX_PATH]{};

IdleDetector detector;
NativeCamera camera;
NativeHud nativeHud;
NativeGarage garage;
const char* lastGarageStatus = nullptr;
std::uintptr_t activeCar = 0;
std::uint64_t previousTick = 0;
bool attempted = false;
POINT previousCursor{};
bool haveCursor = false;
unsigned connectedPads = 0;
State lastState = State::Unavailable;

template<class T>
T Read(std::uintptr_t address) {
    return *reinterpret_cast<const T*>(address);
}

bool Foreground() {
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    return pid == GetCurrentProcessId();
}

bool InputActive() {
    bool active = false;
    for (int key = 1; key < 255; ++key) {
        if (key == VK_SHIFT || key == VK_CONTROL || key == VK_MENU) continue;
        active |= (GetAsyncKeyState(key) & 0x8000) != 0;
    }
    POINT cursor{};
    if (!GetCursorPos(&cursor)) return true;
    active |= haveCursor && (cursor.x != previousCursor.x || cursor.y != previousCursor.y);
    previousCursor = cursor;
    haveCursor = true;

    unsigned pads = 0;
    for (DWORD i = 0; i < XUSER_MAX_COUNT; ++i) {
        XINPUT_STATE state{};
        const DWORD status = XInputGetState(i, &state);
        if (status == ERROR_DEVICE_NOT_CONNECTED) continue;
        if (status != ERROR_SUCCESS) return true;
        pads |= 1u << i;
        const auto& pad = state.Gamepad;
        active |= pad.wButtons != 0 || pad.bLeftTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD ||
            pad.bRightTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD ||
            std::abs(pad.sThumbLX) > XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE ||
            std::abs(pad.sThumbLY) > XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE ||
            std::abs(pad.sThumbRX) > XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE ||
            std::abs(pad.sThumbRY) > XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE;
    }
    active |= pads != connectedPads;
    connectedPads = pads;
    return active;
}

// Require the gameplay scope on the input deque used by FH3's own ANNA action query.
void ObserveGameplay(FH3Context* ctx, void*) {
    bool permitted = false;
    __try {
        const auto input = static_cast<std::uintptr_t>(ctx->rbx);
        const auto deque = input ? Read<std::uintptr_t>(input + 0x38) : 0;
        const auto map = deque ? Read<std::uintptr_t>(deque) : 0;
        const auto table = map ? Read<std::uintptr_t>(map + 8) : 0;
        const auto capacity = map ? Read<std::size_t>(map + 0x10) : 0;
        if (table && capacity && capacity <= 1024 && (capacity & (capacity - 1)) == 0) {
            const auto start = Read<std::size_t>(input + 0x50);
            const auto block = Read<std::uintptr_t>(table + ((start >> 1) & (capacity - 1)) * 8);
            permitted = block && (Read<unsigned>(block + (start & 1) * 8 + 4) & 1) != 0;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        permitted = false;
    }
    gameplaySeen.store(permitted ? GetTickCount64() : 0);
}

Sample ReadSample(void* controller, std::uint64_t now) {
    Sample sample;
    const auto hud = reinterpret_cast<std::uintptr_t>(controller);
    if (!hud || !Read<std::uintptr_t>(hud + 0x118) || !Read<std::uintptr_t>(hud + 0x128)) return sample;
    const auto car = Read<std::uintptr_t>(hud + 0x120);
    if (!car || Read<std::uintptr_t>(car) != reinterpret_cast<std::uintptr_t>(image) + FH3_GAME_FORZACAR_VTABLE ||
        !Read<std::uintptr_t>(car + 0x7378) || Read<int>(car + 0x7398) != 1) return sample;
    const auto* velocity = reinterpret_cast<const float*>(car + 0x7600);
    sample.car = car;
    sample.speed = std::sqrt(velocity[0] * velocity[0] + velocity[1] * velocity[1] + velocity[2] * velocity[2]);
    sample.capturedAt = now;
    sample.valid = true;
    return sample;
}

void LogGarageStatus() {
    if (garage.Status() == lastGarageStatus) return;
    lastGarageStatus = garage.Status();
    api->log(mod, lastGarageStatus);
}

void Tick(void* controller) {
    const auto now = GetTickCount64();
    const auto seen = gameplaySeen.load();
    const bool frameGap = previousTick && (now < previousTick || now - previousTick > kMaxGapMs);
    previousTick = now;
    const bool garageActive = garage.Active();
    const bool active = camera.Active() || garageActive;
    const bool optedIn = enabled.load();
    const bool eligible = (optedIn || active) && seen && seen <= now && now - seen <= kPermissionFreshMs && Foreground() &&
        !frameGap && (active || camera.Ready());
    const bool activity = eligible && InputActive();
    const auto sample = eligible ? ReadSample(controller, now) : Sample{};
    detector.SetDelaySeconds(static_cast<float>(delay.load()));
    const auto result = detector.Update(now, sample, optedIn, eligible, activity);
    if (result.state != lastState) {
        if (optedIn) api->log(mod, StateName(result.state));
        lastState = result.state;
    }
    if (result.state != State::Ready) attempted = false;

    if (active) {
        const bool sameMode = garageActive == garageMode.load();
        if (sameMode && result.state == State::Ready && sample.car == activeCar &&
            (garageActive ? garage.Update(sample.car, now) : camera.Update(now))) {
            if (garageActive) LogGarageStatus();
            nativeHud.Request(hideHud.load());
            return;
        }
        nativeHud.Request(false);
        bool restored = false;
        if (garageActive) {
            if (garage.Stop() && garage.OwnsStoppedScene()) restored = camera.RestoreGarageView();
        } else {
            restored = camera.Stop();
        }
        if (!garage.Active() && !camera.Active()) {
            activeCar = 0;
            api->log(mod, restored ? "Restored driving camera." : "Cinematic camera ownership ended.");
        }
        return;
    }
    if (result.state != State::Ready || !garageMode.load()) {
        garage.Stop();
        lastGarageStatus = nullptr;
    }
    if (result.state != State::Ready || attempted) return;
    if (garageMode.load()) {
        if (!camera.SaveGarageView()) {
            attempted = true;
            api->log(mod, "Could not capture the driving view for garage playback.");
            return;
        }
        const bool started = garage.Start(sample.car, now);
        LogGarageStatus();
        attempted = started || !garage.Waiting();
        if (!started) return;
    } else {
        attempted = true;
        if (!camera.Start(now)) {
            api->log(mod, "FH3 native orbit unavailable in this scene.");
            return;
        }
        api->log(mod, "Started FH3 native orbit.");
    }
    activeCar = sample.car;
    nativeHud.Request(hideHud.load());
}

void HudTick(void* controller) {
    originalHudUpdate(controller);
    if (faulted.load() || (!enabled.load() && !callbackThread.load())) return;
    DWORD unset = 0;
    const DWORD current = GetCurrentThreadId();
    if (!callbackThread.compare_exchange_strong(unset, current) && unset != current) return;
    __try {
        Tick(controller);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        faulted.store(true);
        nativeHud.Request(false);
        __try {
            camera.Stop();
            if (garage.Stop() && garage.OwnsStoppedScene()) camera.RestoreGarageView();
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
        api->log(mod, "Native camera or telemetry fault. Restart the game before retrying.");
    }
}

bool ConfigureImage() {
    __try {
        // wait_for_code selects the game's mapping. Check the exact native
        // layouts this mod reads before creating either platform hook.
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(image);
        if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew < static_cast<LONG>(sizeof(IMAGE_DOS_HEADER)) ||
            dos->e_lfanew > 4096) return false;
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(image + dos->e_lfanew);
        static constexpr unsigned char anna[] = {0x84, 0xC0, 0x74, 0x5B, 0x44, 0x38, 0xBF, 0x28};
        return nt->Signature == IMAGE_NT_SIGNATURE && nt->FileHeader.TimeDateStamp == FH3_GAME_TIMESTAMP &&
            nt->OptionalHeader.SizeOfImage == FH3_GAME_SIZEOFIMAGE &&
            std::memcmp(image + kAnnaInput, anna, sizeof anna) == 0 && camera.Configure(image);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

DWORD WINAPI Install(void*) {
    image = static_cast<const unsigned char*>(api->wait_for_code(60000));
    if (!image || !ConfigureImage()) {
        api->log(mod, "Camera hooks skipped. Unsupported or unavailable FH3 game image.");
        return 0;
    }

    auto* gameplay = api->hook_instruction(mod, "Idle Camera: freeroam input", const_cast<unsigned char*>(image) + kAnnaInput,
        ObserveGameplay, nullptr);
    auto* hud = api->hook_function(mod, "Idle Camera: HUD controller update", const_cast<unsigned char*>(image) + kHudUpdate,
        reinterpret_cast<void*>(HudTick), reinterpret_cast<void**>(&originalHudUpdate));
    if (!gameplay || !hud || !api->enable_hooks(mod, nullptr)) {
        api->disable_hooks(mod, nullptr);
        api->log(mod, "Camera hooks unavailable. Check the platform log for hook conflicts.");
        return 0;
    }
    if (!nativeHud.Install(api, mod, const_cast<unsigned char*>(image)))
        api->log(mod, "HUD hiding unavailable. Cinematics will leave the HUD visible.");
    else
        api->log(mod, "Native HUD opacity hooks ready.");
    if (garage.Configure(image) || garageAssetsAvailable) api->log(mod, garage.Status());
    api->log(mod, "FH3 orbit development backend ready. Enable it from the MODS page.");
    return 0;
}

void LoadSettings() {
    const auto length = GetModuleFileNameW(reinterpret_cast<HMODULE>(&__ImageBase), iniPath, MAX_PATH);
    auto* slash = length && length < MAX_PATH ? std::wcsrchr(iniPath, L'\\') : nullptr;
    constexpr wchar_t name[] = L"FH3_IdleCamera.ini";
    if (!slash || (slash - iniPath) + _countof(name) >= MAX_PATH) {
        iniPath[0] = 0;
        return;
    }
    std::memcpy(slash + 1, name, sizeof name);
    const auto seconds = GetPrivateProfileIntW(kSettingsSection, L"DelaySeconds", 20, iniPath);
    if (ValidDelaySeconds(static_cast<float>(seconds))) delay.store(static_cast<int>(seconds));
}

void SetDelay(void*, const char*, float value) {
    if (!ValidDelaySeconds(value)) return;
    const auto seconds = static_cast<int>(value);
    delay.store(seconds);
    wchar_t text[4]{};
    _itow_s(seconds, text, 10);
    if (!iniPath[0] || !WritePrivateProfileStringW(kSettingsSection, L"DelaySeconds", text, iniPath))
        api->log(mod, "Could not save the idle delay. The new delay applies for this session.");
}

} // namespace

FH3MOD_EXPORT int fh3mod_init(const FH3ModApi* platform) {
    if (!platform || platform->api_version < 17 ||
        platform->size < offsetof(FH3ModApi, hook_instruction) + sizeof(platform->hook_instruction)) return 1;
    api = platform;
    FH3ModInfo info{};
    info.size = sizeof info;
    info.name = "FH3 Idle Camera";
    info.version = "1.0.0-dev";
    info.github_repo = "suderek22/FH3_IdleCamera";
    info.platform_version = "1.4.2";
    info.description = "Experimental automatic orbit camera for a parked car in freeroam.";
    info.offline_only = 1;
    mod = api->register_mod(&info);
    if (!mod) return 1;

    LoadSettings();
    wchar_t dllPath[MAX_PATH]{};
    const DWORD pathLength = GetModuleFileNameW(reinterpret_cast<HMODULE>(&__ImageBase), dllPath, MAX_PATH);
    garageAssetsAvailable = pathLength && pathLength < MAX_PATH && garage.RegisterAssets(api, mod, dllPath);
    if (!garageAssetsAvailable) api->log(mod, garage.Status());
    FH3Setting toggle{};
    toggle.size = sizeof toggle;
    toggle.key = "Enabled";
    toggle.label = "Enable idle camera";
    toggle.description = "Try the native orbit after the car sits idle. Off at startup.";
    toggle.on_change = [](void*, const char*, int value) { enabled.store(value != 0); };
    if (!api->add_setting(mod, &toggle)) return 1;

    FH3Setting hud{};
    hud.size = sizeof hud;
    hud.key = "HideHud";
    hud.label = "Hide game HUD";
    hud.description = "Hide the freeroam HUD while the idle camera plays.";
    hud.value = 1;
    hud.on_change = [](void*, const char*, int value) { hideHud.store(value != 0); };
    if (!api->add_setting(mod, &hud)) return 1;

    if (garageAssetsAvailable) {
        static const char* const modes[] = {"Replay orbit", "Original Autoshow (experimental)"};
        FH3Setting mode{};
        mode.size = sizeof mode;
        mode.key = "CameraMode";
        mode.label = "Cinematic sequence";
        mode.description = "Choose the native replay orbit or the camera-only Autoshow sequence.";
        mode.kind = FH3_SETTING_CHOICE;
        mode.choices = modes;
        mode.choice_count = 2;
        mode.on_change = [](void*, const char*, int value) { garageMode.store(value == 1); };
        if (!api->add_setting(mod, &mode)) return 1;
    }

    FH3Setting slider{};
    slider.size = sizeof slider;
    slider.key = "DelaySeconds";
    slider.label = "Idle delay (seconds)";
    slider.description = "Time the car must sit idle before the camera starts.";
    slider.kind = FH3_SETTING_SLIDER;
    slider.min = kMinDelaySeconds;
    slider.max = kMaxDelaySeconds;
    slider.step = kDelayStepSeconds;
    slider.slider_value = static_cast<float>(delay.load());
    slider.on_slide = SetDelay;
    if (!api->add_setting(mod, &slider)) return 1;

    const HANDLE worker = CreateThread(nullptr, 0, Install, nullptr, 0, nullptr);
    if (!worker) return 1;
    CloseHandle(worker);
    return 0;
}
