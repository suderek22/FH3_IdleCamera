#pragma once

#include <cstdint>

struct FH3ModApi;
struct FH3Mod;

namespace idle_camera {

class NativeGarage {
public:
    bool RegisterAssets(const FH3ModApi* api, FH3Mod* mod, const wchar_t* dllPath);
    bool Configure(const unsigned char* image);
    bool Start(std::uintptr_t car, std::uint64_t now);
    bool Update(std::uintptr_t car, std::uint64_t now);
    bool Stop();
    bool Active() const { return playing_; }
    bool Waiting() const { return (pending_ && !cancelled_) || reloading_; }
    bool OwnsStoppedScene() const { return stoppedOwned_; }
    const char* Status() const { return status_; }

private:
    enum class Action { Start, Update, Stop };
    bool Execute(Action action, std::uintptr_t car, std::uint64_t now);
    bool Run(Action action, std::uintptr_t component, std::uintptr_t car, std::uint64_t now);
    bool Fail(const char* status);

    const unsigned char* image_ = nullptr;
    bool assets_ = false;
    bool faulted_ = false;
    bool pending_ = false;
    bool playing_ = false;
    bool cancelled_ = false;
    bool reloading_ = false;
    bool stoppedOwned_ = false;
    std::uintptr_t component_ = 0;
    std::uintptr_t scene_ = 0;
    std::uintptr_t car_ = 0;
    std::uint64_t requestedAt_ = 0;
    float lastTime_ = 0;
    const char* status_ = "Garage assets unavailable.";
};

} // namespace idle_camera
