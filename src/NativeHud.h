#pragma once

#include <atomic>
#include <cstdint>

struct FH3ModApi;
struct FH3Mod;

namespace idle_camera {

class NativeHud {
public:
    bool Install(const FH3ModApi* api, FH3Mod* mod, unsigned char* image);
    void Request(bool hide);

private:
    using Callback = void (*)(void*);
    static void Tick(void* page);
    static void Update(void* ui);
    void Pump(void* page, bool wanted);
    void* Root(void* page) const;
    void ReleaseHeld();
    float Opacity(void* root) const;
    void SetOpacity(void* root, float value) const;

    static NativeHud* instance_;
    const FH3ModApi* api_ = nullptr;
    FH3Mod* mod_ = nullptr;
    unsigned char* image_ = nullptr;
    Callback tick_ = nullptr;
    Callback update_ = nullptr;
    std::atomic<std::uint64_t> request_{0};
    std::atomic<bool> ready_{false};
    std::atomic<unsigned long> hudThread_{0};
    std::uint64_t lastHudFrame_ = 0;
    void* held_ = nullptr;
    void* heldPage_ = nullptr;
    bool faulted_ = false;
    bool diagnosed_ = false;
    float previousOpacity_ = 1;
};

} // namespace idle_camera
