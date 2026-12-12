#pragma once

#include <cstddef>
#include <cstdint>

namespace idle_camera {

class NativeCamera {
public:
    bool Configure(const unsigned char* image);
    bool Ready();
    bool Start(std::uint64_t now);
    bool Update(std::uint64_t now);
    bool Stop();
    bool SaveGarageView();
    bool RestoreGarageView();
    bool Active() const { return previousGroup_ >= 0; }

private:
    struct View {
        std::uintptr_t director = 0;
        std::uintptr_t camera = 0;
        std::uintptr_t shots = 0;
        std::uintptr_t previousCamera = 0;
        std::size_t count = 0;
        int group = -1;
    };

    bool Capture(View& view);
    bool Owns(const View& view) const;
    bool Select(const View& view, std::uint64_t now);
    std::uint64_t ShotDuration(const View& view) const;
    void SetGroup(std::uintptr_t director, int group);
    std::uintptr_t Presentation() const;

    const unsigned char* image_ = nullptr;
    View lease_{};
    View garageView_{};
    std::uintptr_t presentation_ = 0;
    int previousGroup_ = -1;
    double previousTime_ = 0;
    std::size_t shot_ = 0;
    std::uint64_t started_ = 0;
    int label_ = 19;
};

} // namespace idle_camera
