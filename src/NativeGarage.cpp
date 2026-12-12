#include "NativeGarage.h"

#include "NativeShared.h"
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>

#include "fh3mod.h"

namespace idle_camera {
namespace {

constexpr auto kLookup = 0xE23D50;
constexpr auto kComponentVtable = 0x4320FC8;
constexpr auto kLoad = 0x600070;
constexpr auto kPlay = 0x6036A0;
constexpr auto kStop = 0x608BB0;
constexpr auto kUnload = 0x609140;
constexpr auto kScene = 0x609AC0;
constexpr auto kState = 0x568;
constexpr auto kResource = 0x550;
constexpr auto kSetGridIndex = 0x3D0;
constexpr auto kTimeline = 0x70;
constexpr auto kDuration = 0x48;
constexpr auto kTimelineTime = 0x54;
constexpr auto kPlaybackSpeed = 0x140;
constexpr auto kTargetSpeed = 0x144;
constexpr auto kLoadTimeoutMs = 10000;
constexpr float kExpectedDuration = 71.2f;

struct GameString {
    union {
        char small[16];
        const char* pointer;
    } value{};
    std::size_t length = 0;
    std::size_t capacity = 15;

    explicit GameString(const char* text) : length(std::strlen(text)) {
        if (length <= 15) std::memcpy(value.small, text, length + 1);
        else {
            value.pointer = text;
            capacity = length;
        }
    }
};
static_assert(sizeof(GameString) == 32);

template<class T>
T Read(std::uintptr_t address) {
    return *reinterpret_cast<const T*>(address);
}

bool IsStopped(std::uintptr_t scene) {
    return Read<float>(scene + kPlaybackSpeed) == 0 && Read<float>(scene + kTargetSpeed) == 0;
}

} // namespace

bool NativeGarage::RegisterAssets(const FH3ModApi* api, FH3Mod* mod, const wchar_t* dllPath) {
    const auto folder = std::filesystem::path(dllPath).parent_path() / "FH3_IdleCamera" / "garage";
    struct File {
        const char* local;
        const char* media;
        std::vector<char> bytes{};
    };
    File files[] = {
        {"IdleCameraGarage.xml", "Cinematics/Global/IdleCamera/IdleCameraGarage.xml"},
        {"Australia/entities_offline_freeroam.xml", "EntityModel/Entities/Australia/entities_offline_freeroam.xml"},
        {"Island/entities_offline_freeroam.xml", "EntityModel/Entities/Island/entities_offline_freeroam.xml"},
        {"Mountain/entities_offline_freeroam.xml", "EntityModel/Entities/Mountain/entities_offline_freeroam.xml"}
    };
    for (auto& file : files) {
        std::ifstream input(folder / file.local, std::ios::binary | std::ios::ate);
        if (!input) return false;
        const auto size = input.tellg();
        if (size <= 0 || size > 4 * 1024 * 1024) return false;
        file.bytes.resize(static_cast<std::size_t>(size));
        input.seekg(0);
        if (!input.read(file.bytes.data(), size)) return false;
    }
    for (const auto& file : files) {
        if (!api->set_file(mod, file.media, file.bytes.data(), file.bytes.size())) {
            for (const auto& registered : files) {
                if (&registered == &file) break;
                api->clear_file(mod, registered.media);
            }
            status_ = "Garage asset registration failed. Check the platform log for media conflicts.";
            return false;
        }
    }
    assets_ = true;
    return true;
}

bool NativeGarage::Configure(const unsigned char* image) {
    if (!assets_) return false;
    constexpr unsigned char lookup[] = {0x48, 0x8B, 0xC4, 0x57, 0x48, 0x81, 0xEC, 0x90, 0, 0, 0};
    constexpr unsigned char load[] = {0x48, 0x89, 0x5C, 0x24, 8, 0x57, 0x48, 0x83, 0xEC, 0x40};
    constexpr unsigned char play[] = {0xC5, 0xFA, 0x10, 0x0D, 0x54, 0xE6, 0xF5, 0x02, 0xE9};
    constexpr unsigned char stop[] = {0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x83, 0xB9, 0x68, 0x05};
    constexpr unsigned char unload[] = {0x48, 0x8B, 0xC4, 0x57, 0x48, 0x83, 0xEC, 0x70};
    constexpr unsigned char scene[] = {0x40, 0x57, 0x48, 0x83, 0xEC, 0x40, 0x48, 0xC7, 0x44, 0x24};
    if (std::memcmp(image + kLookup, lookup, sizeof lookup) ||
        std::memcmp(image + kLoad, load, sizeof load) || std::memcmp(image + kPlay, play, sizeof play) ||
        std::memcmp(image + kStop, stop, sizeof stop) || std::memcmp(image + kUnload, unload, sizeof unload) ||
        std::memcmp(image + kScene, scene, sizeof scene)) {
        status_ = "Garage backend unavailable on this game image.";
        return false;
    }
    image_ = image;
    status_ = "Garage backend ready.";
    return true;
}

bool NativeGarage::Fail(const char* status) {
    status_ = status;
    return false;
}

bool NativeGarage::Execute(Action action, std::uintptr_t car, std::uint64_t now) {
    if (!image_ || (faulted_ && action != Action::Stop)) return false;
    __try {
        NativeShared result;
        const GameString entity("track_route/idlecamera_cinematic");
        const GameString camera("camera");
        __try {
            reinterpret_cast<void (*)(NativeShared*, const GameString*, const GameString*)>(image_ + kLookup)(
                &result, &entity, &camera);
            return Run(action, result.object, car, now);
        } __finally {
            ReleaseNativeShared(result);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        faulted_ = true;
        return Fail("Native garage operation faulted. Restart the game before retrying.");
    }
}

bool NativeGarage::Run(Action action, std::uintptr_t component, std::uintptr_t car, std::uint64_t now) {
    reloading_ = false;
    if (!component || Read<std::uintptr_t>(component) != reinterpret_cast<std::uintptr_t>(image_) + kComponentVtable) {
        pending_ = playing_ = false;
        component_ = scene_ = 0;
        return Fail("Dedicated garage camera component not found.");
    }
    if (component_ != component) {
        pending_ = playing_ = false;
        component_ = component;
        scene_ = car_ = 0;
    }
    if (action == Action::Update && !playing_) return Fail("Garage component ownership changed.");
    if (Read<unsigned char>(component + kSetGridIndex) != 0)
        return Fail("Garage component requests grid-index changes.");

    const int state = Read<int>(component + kState);
    const auto resource = Read<std::uintptr_t>(component + kResource);
    if (state < 0 || state > 4) return Fail("Unsupported garage component state.");
    const auto scene = state == 4 && resource
        ? reinterpret_cast<std::uintptr_t (*)(std::uintptr_t)>(image_ + kScene)(component) : 0;

    if (action == Action::Stop) {
        if (!playing_) return true;
        if (scene && scene == scene_) {
            reinterpret_cast<void (*)(std::uintptr_t)>(image_ + kStop)(component);
            if (!IsStopped(scene)) return Fail("Garage scene did not stop.");
            stoppedOwned_ = true;
        }
        playing_ = false;
        return true;
    }

    if (playing_) {
        if (!scene || scene != scene_ || car_ != car) return Fail("Garage scene ownership changed.");
        if (IsStopped(scene)) return Fail("Garage scene stopped before cancellation.");
        const auto timeline = Read<std::uintptr_t>(scene + kTimeline);
        if (!timeline) return Fail("Garage timeline disappeared.");
        const float time = Read<float>(timeline + kTimelineTime);
        if (!std::isfinite(time) || time < 0 || time > kExpectedDuration + 1)
            return Fail("Garage timeline time is invalid.");
        if (lastTime_ > kExpectedDuration - 1 && time < 1)
            status_ = "Original Autoshow garage sequence looped.";
        lastTime_ = time;
        return true;
    }

    if (!pending_) {
        if (state == 4 && scene == scene_ && scene && IsStopped(scene)) {
            reinterpret_cast<void (*)(std::uintptr_t, const char*)>(image_ + kUnload)(component, "");
            scene_ = 0;
            reloading_ = true;
            return Fail("Reloading garage scene for the new idle period.");
        }
        if (state != 0 || resource) return Fail("Garage component is not unloaded.");
        pending_ = true;
        cancelled_ = false;
        car_ = car;
        requestedAt_ = now;
        reinterpret_cast<void (*)(std::uintptr_t, unsigned)>(image_ + kLoad)(component, 0x60000);
        return Fail("Loading camera-only garage sequence.");
    }

    if (cancelled_ && scene && IsStopped(scene)) {
        reinterpret_cast<void (*)(std::uintptr_t, const char*)>(image_ + kUnload)(component, "");
        pending_ = false;
        scene_ = 0;
        reloading_ = true;
        return Fail("Reloading cancelled garage scene.");
    }
    if (now < requestedAt_ || now - requestedAt_ > kLoadTimeoutMs) {
        cancelled_ = true;
        return Fail("Garage scene load expired.");
    }
    if (car_ != car) cancelled_ = true;
    if (!scene || cancelled_) return false;
    const auto timeline = Read<std::uintptr_t>(scene + kTimeline);
    if (!timeline || !Read<std::uintptr_t>(scene + 0x60)) return false;
    const auto duration = Read<float>(timeline + kDuration);
    if (!std::isfinite(duration) || std::fabs(duration - kExpectedDuration) > 0.01f || !IsStopped(scene)) {
        pending_ = false;
        return Fail("Garage resource did not match the stopped 71.2-second scene.");
    }
    scene_ = scene;
    pending_ = false;
    playing_ = true;
    reinterpret_cast<void (*)(std::uintptr_t)>(image_ + kPlay)(component);
    if (IsStopped(scene)) {
        playing_ = false;
        return Fail("Garage playback did not start.");
    }
    lastTime_ = 0;
    status_ = "Started original Autoshow garage sequence.";
    return true;
}

bool NativeGarage::Start(std::uintptr_t car, std::uint64_t now) {
    return Execute(Action::Start, car, now);
}

bool NativeGarage::Update(std::uintptr_t car, std::uint64_t now) {
    return Execute(Action::Update, car, now);
}

bool NativeGarage::Stop() {
    stoppedOwned_ = false;
    if (pending_) cancelled_ = true;
    return !playing_ || Execute(Action::Stop, 0, 0);
}

} // namespace idle_camera
