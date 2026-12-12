#include "NativeHud.h"

#include <windows.h>
#include <cstdio>
#include <cstring>

#include "fh3mod.h"

namespace idle_camera {
namespace {

constexpr auto kHudVtable = 0x4565C20;
constexpr auto kTickSlot = kHudVtable + 0x580;
constexpr auto kTick = 0x14E3340;
constexpr auto kUpdate = 0x1F0E440;
constexpr auto kGridVtable = 0x46BF200;
constexpr auto kMakeString = 0x2094100;
constexpr auto kFreeString = 0x2095E20;
constexpr auto kFindName = 0x20EA170;
constexpr auto kReadLocalValue = 0x1FCEA50;
constexpr auto kDefaultOpacity = 0x3561CFC;
constexpr auto kLocalOpacityDefault = 0x4FC33E8;
constexpr auto kOpacitySeen = 0x4FC33F0;
constexpr auto kOpacityId = 0x4FC33F4;
constexpr auto kUnsetValue = 0x4FF6298;
constexpr auto kSetOpacity = 0x200FA90;
constexpr auto kDestroy = 0x31EB20;

bool Supported(unsigned char* image) {
    constexpr unsigned char find[] = {0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0xDA, 0x49, 0x8B, 0xD0};
    constexpr unsigned char read[] = {0x48, 0x89, 0x5C, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x57};
    constexpr unsigned char set[] = {0xC5, 0xFA, 0x11, 0x4C, 0x24, 0x10, 0x53, 0x48, 0x83, 0xEC, 0x30};
    constexpr unsigned char update[] = {0x40, 0x57, 0x48, 0x83, 0xEC, 0x30, 0x48, 0xC7, 0x44, 0x24, 0x20, 0xFE};
    return *reinterpret_cast<unsigned char**>(image + kTickSlot) == image + kTick &&
        !std::memcmp(image + kFindName, find, sizeof find) &&
        !std::memcmp(image + kReadLocalValue, read, sizeof read) &&
        !std::memcmp(image + kSetOpacity, set, sizeof set) &&
        !std::memcmp(image + kUpdate, update, sizeof update);
}

} // namespace

NativeHud* NativeHud::instance_ = nullptr;

bool NativeHud::Install(const FH3ModApi* api, FH3Mod* mod, unsigned char* image) {
    if (!Supported(image)) return false;
    api_ = api;
    mod_ = mod;
    image_ = image;
    instance_ = this;
    FH3Hook* const hooks[] = {
        api->hook_pointer(mod, "Idle Camera: HUD page update", reinterpret_cast<void**>(image + kTickSlot),
            reinterpret_cast<void*>(Tick), reinterpret_cast<void**>(&tick_)),
        api->hook_function(mod, "Idle Camera: HUD UI update", image + kUpdate,
            reinterpret_cast<void*>(Update), reinterpret_cast<void**>(&update_)),
    };
    for (auto* hook : hooks) {
        if (!hook || !api->enable_hooks(mod, hook)) {
            for (auto* installed : hooks) if (installed) api->disable_hooks(mod, installed);
            return false;
        }
    }
    ready_.store(true);
    return true;
}

void NativeHud::Request(bool hide) {
    request_.store(hide ? GetTickCount64() : 0);
}

// The UI layers update calls this slot only for the current page in each layer.
void NativeHud::Tick(void* page) {
    auto& self = *instance_;
    self.tick_(page);
    if (!self.ready_.load()) return;
    const auto current = GetCurrentThreadId();
    unsigned long unset = 0;
    if (!self.hudThread_.compare_exchange_strong(unset, current) && unset != current) return;
    const auto now = GetTickCount64();
    self.lastHudFrame_ = now;
    const auto request = self.request_.load();
    self.Pump(page, request && request <= now && now - request <= 250);
}

void NativeHud::Update(void* ui) {
    auto& self = *instance_;
    self.update_(ui);
    if (!self.ready_.load() || self.hudThread_.load() != GetCurrentThreadId() || !self.held_) return;
    const auto now = GetTickCount64();
    const auto request = self.request_.load();
    if (!request || request > now || now - request > 250 || now - self.lastHudFrame_ > 250)
        self.Pump(nullptr, false);
}

void* NativeHud::Root(void* page) const {
    if (*reinterpret_cast<unsigned char**>(page) != image_ + kHudVtable) return nullptr;
    alignas(16) unsigned char name[128]{};
    void* scratch[2]{};
    reinterpret_cast<void (*)(void*, const char*, int)>(image_ + kMakeString)(name, "LayoutRoot", -1);
    void* root = nullptr;
    __try {
        root = reinterpret_cast<void* (*)(void*, void*, void*)>(image_ + kFindName)(page, name, scratch);
    } __finally {
        reinterpret_cast<void (*)(void*)>(image_ + kFreeString)(name);
    }
    return root && *reinterpret_cast<unsigned char**>(root) == image_ + kGridVtable ? root : nullptr;
}

float NativeHud::Opacity(void* root) const {
    // Read the same value as the native UIElement opacity getter, using
    // LayoutRoot's verified Grid type. No boxed value is allocated here.
    const auto flags = *reinterpret_cast<const unsigned*>(static_cast<unsigned char*>(root) + 0x78);
    if ((flags & 8) == 0) return *reinterpret_cast<const float*>(image_ + kDefaultOpacity);
    const unsigned char* value = nullptr;
    if (image_[kOpacitySeen]) {
        const auto id = *reinterpret_cast<const unsigned*>(image_ + kOpacityId);
        value = reinterpret_cast<const unsigned char* (*)(void*, unsigned)>(image_ + kReadLocalValue)(root, id);
    }
    if (!value || value == image_ + kUnsetValue)
        value = *reinterpret_cast<const unsigned char* const*>(image_ + kLocalOpacityDefault);
    return value ? *reinterpret_cast<const float*>(value + 0x28) : -1;
}

void NativeHud::SetOpacity(void* root, float value) const {
    reinterpret_cast<void (*)(void*, float)>(image_ + kSetOpacity)(root, value);
}

void NativeHud::ReleaseHeld() {
    void* root = held_;
    held_ = nullptr;
    heldPage_ = nullptr;
    __try {
        if (*reinterpret_cast<unsigned char**>(root) == image_ + kGridVtable && Opacity(root) == 0) {
            SetOpacity(root, previousOpacity_);
            api_->log(mod_, "Restored HUD opacity.");
        }
    } __finally {
        if (--*reinterpret_cast<int*>(static_cast<unsigned char*>(root) + 0x10) == 0)
            reinterpret_cast<void (*)(void*)>(image_ + kDestroy)(root);
    }
}

void NativeHud::Pump(void* page, bool wanted) {
    if (faulted_ || (!wanted && !held_) || (wanted && held_ && page == heldPage_)) return;
    __try {
        void* root = wanted && page ? Root(page) : nullptr;
        if (held_ && root != held_) ReleaseHeld();
        if (!held_ && root) {
            const float opacity = Opacity(root);
            if (!diagnosed_) {
                diagnosed_ = true;
                char message[100];
                std::snprintf(message, sizeof message, "Freeroam HUD LayoutRoot opacity is %.6f.",
                    static_cast<double>(opacity));
                api_->log(mod_, message);
            }
            if (opacity > 0 && opacity <= 1) {
                ++*reinterpret_cast<int*>(static_cast<unsigned char*>(root) + 0x10);
                held_ = root;
                heldPage_ = page;
                previousOpacity_ = opacity;
                SetOpacity(root, 0);
                if (Opacity(root) == 0) api_->log(mod_, "Hid the freeroam HUD.");
                else {
                    ReleaseHeld();
                    faulted_ = true;
                    api_->log(mod_, "HUD opacity change did not take.");
                }
            }
        } else if (wanted && !root && !diagnosed_) {
            diagnosed_ = true;
            api_->log(mod_, "Freeroam HUD LayoutRoot lookup failed.");
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        faulted_ = true;
        __try {
            if (held_) ReleaseHeld();
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
        api_->log(mod_, "HUD opacity operation faulted. HUD hiding disabled for this session.");
    }
}

} // namespace idle_camera
