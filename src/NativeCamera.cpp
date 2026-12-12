// FH3 native camera layout adapted from FH3-ANNA. See THIRD-PARTY-NOTICES.txt.
#include "NativeCamera.h"

#include "NativeShared.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace idle_camera {
namespace {

constexpr auto kPresentationManager = 0x4E5BB48;
constexpr auto kGetPresentation = 0x1724E60;
constexpr auto kGetPlayerViews = 0x1920460;
constexpr auto kClearCinematicViews = 0x19345D0;
constexpr auto kCinematicVtable = 0x4712370;
constexpr auto kDirectorGlobal = 0x4E6CAF0;
constexpr auto kGetGroup = 0x447250;
constexpr auto kSetGroup = 0x18F0F40;
constexpr auto kDirectorVtable = 0x42EF2B0;
constexpr auto kRelativeVtable = 0x42EF648;
constexpr int kRelativeGroup = 13;
constexpr std::size_t kGroupSize = 64;
constexpr std::size_t kShotSize = 0x5B0;
constexpr auto kShotTime = 0x890;

template<class T>
T Read(std::uintptr_t address) {
    return *reinterpret_cast<const T*>(address);
}

template<class T>
void Write(std::uintptr_t address, T value) {
    *reinterpret_cast<T*>(address) = value;
}

std::size_t Count(std::uintptr_t begin, std::uintptr_t end, std::size_t stride) {
    return begin && end > begin && (end - begin) % stride == 0 ? (end - begin) / stride : 0;
}

} // namespace

bool NativeCamera::Configure(const unsigned char* image) {
    static constexpr unsigned char getter[] = {0x48, 0x83, 0xEC, 0x58, 0x48, 0x8D, 0x54, 0x24, 0x20};
    static constexpr unsigned char setter[] = {0x48, 0x89, 0x5C, 0x24, 0x18, 0x48, 0x89, 0x74,
        0x24, 0x20, 0x57, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0x81, 0xB0, 0x01, 0, 0};
    if (std::memcmp(image + kGetGroup, getter, sizeof getter) ||
        std::memcmp(image + kSetGroup, setter, sizeof setter)) return false;
    image_ = image;
    return true;
}

bool NativeCamera::Capture(View& view) {
    view.director = Read<std::uintptr_t>(reinterpret_cast<std::uintptr_t>(image_) + kDirectorGlobal);
    if (!view.director || Read<std::uintptr_t>(view.director) !=
        reinterpret_cast<std::uintptr_t>(image_) + kDirectorVtable) return false;
    const auto groups = Read<std::uintptr_t>(view.director + 0x1A8);
    const auto end = Read<std::uintptr_t>(view.director + 0x1B0);
    const auto count = Count(groups, end, kGroupSize);
    const auto depth = Read<std::size_t>(view.director + 0x1F0);
    if (count <= kRelativeGroup || count > 32 || !depth || depth > 32) return false;
    const auto current = reinterpret_cast<const int* (*)(std::uintptr_t)>(image_ + kGetGroup)(
        view.director + 0x1D0);
    if (!current || *current < 0 || static_cast<std::size_t>(*current) >= count) return false;
    view.group = *current;
    const auto prior = Active() ? previousGroup_ : view.group;
    view.previousCamera = Read<std::uintptr_t>(groups + prior * kGroupSize + 0x30);
    view.camera = Read<std::uintptr_t>(groups + kRelativeGroup * kGroupSize + 0x30);
    const auto active = Read<std::uintptr_t>(view.director + 0x228);
    if (!view.previousCamera || active != Read<std::uintptr_t>(groups + view.group * kGroupSize + 0x30) ||
        !view.camera || Read<std::uintptr_t>(view.camera) !=
            reinterpret_cast<std::uintptr_t>(image_) + kRelativeVtable) return false;
    const auto data = Read<std::uintptr_t>(view.camera + 0x1B8);
    if (!data || Read<unsigned>(data) != 3) return false;
    view.shots = Read<std::uintptr_t>(data + 8);
    view.count = Count(view.shots, Read<std::uintptr_t>(data + 0x10), kShotSize);
    return view.count && view.count <= 1024;
}

bool NativeCamera::Owns(const View& view) const {
    return view.group == kRelativeGroup && view.director == lease_.director &&
        view.camera == lease_.camera && view.previousCamera == lease_.previousCamera &&
        view.shots == lease_.shots && view.count == lease_.count &&
        Read<double>(view.camera + kShotTime) == static_cast<double>(shot_) + 0.5;
}

void NativeCamera::SetGroup(std::uintptr_t director, int group) {
    reinterpret_cast<void (*)(std::uintptr_t, int)>(image_ + kSetGroup)(director, group);
}

bool NativeCamera::Select(const View& view, std::uint64_t now) {
    const int preferred = label_ == 17 ? 19 : 17;
    for (const int label : {preferred, label_}) {
        for (std::size_t step = 1; step <= view.count; ++step) {
            const auto idx = (shot_ + step) % view.count;
            const auto entry = view.shots + idx * kShotSize;
            if (Read<unsigned char>(entry + 0x20) != label ||
                Read<float>(entry + 0x28) != static_cast<float>(idx)) continue;
            shot_ = idx;
            label_ = label;
            started_ = now;
            Write(view.camera + kShotTime, static_cast<double>(idx) + 0.5);
            return true;
        }
    }
    return false;
}

std::uint64_t NativeCamera::ShotDuration(const View& view) const {
    const auto animation = view.camera + 0x1C0;
    const auto config = Read<std::uintptr_t>(animation + 0x1A8);
    const auto keys = Read<std::uintptr_t>(animation + 0x1B0);
    const auto end = Read<std::uintptr_t>(animation + 0x1B8);
    if (config != view.shots + shot_ * kShotSize + 0x80 || !Count(keys, end, 64)) return 8000;
    const float duration = Read<float>(end - 64) - Read<float>(keys);
    return std::isfinite(duration)
        ? static_cast<std::uint64_t>(std::clamp(duration, 3.0f, 15.0f) * 1000)
        : 8000;
}

bool NativeCamera::Ready() {
    View view;
    return Capture(view) && (Active() ? Owns(view) : view.group <= 4);
}

bool NativeCamera::Start(std::uint64_t now) {
    View view;
    if (Active() || !Capture(view) || view.group > 4) return false;
    previousTime_ = Read<double>(view.camera + kShotTime);
    if (!std::isfinite(previousTime_)) return false;
    shot_ = view.count - 1;
    label_ = 19;
    if (!Select(view, now)) return false;
    lease_ = view;
    previousGroup_ = view.group;
    SetGroup(view.director, kRelativeGroup);
    View current;
    if (Capture(current) && Owns(current)) return true;
    if (Capture(current) && current.group == previousGroup_ && current.camera == view.camera &&
        current.director == view.director && current.shots == view.shots)
        Write(view.camera + kShotTime, previousTime_);
    previousGroup_ = -1;
    return false;
}

bool NativeCamera::Update(std::uint64_t now) {
    View view;
    if (!Capture(view) || !Owns(view)) return false;
    return now - started_ < ShotDuration(view) || Select(view, now);
}

bool NativeCamera::Stop() {
    if (!Active()) return false;
    View view;
    const bool owned = Capture(view) && Owns(view);
    if (owned) {
        SetGroup(view.director, previousGroup_);
        View restored;
        if (!Capture(restored) || restored.group != previousGroup_ || restored.director != view.director ||
            restored.camera != view.camera || restored.shots != view.shots) return false;
        Write(view.camera + kShotTime, previousTime_);
    }
    previousGroup_ = -1;
    return owned;
}

std::uintptr_t NativeCamera::Presentation() const {
    const auto manager = Read<std::uintptr_t>(reinterpret_cast<std::uintptr_t>(image_) + kPresentationManager);
    return manager ? reinterpret_cast<std::uintptr_t (*)(std::uintptr_t)>(image_ + kGetPresentation)(manager) : 0;
}

bool NativeCamera::SaveGarageView() {
    garageView_ = {};
    presentation_ = 0;
    static constexpr unsigned char presentation[] = {0x48, 0x8B, 0x41, 0x58, 0xC3};
    static constexpr unsigned char views[] = {0x40, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x44, 0x8B, 0x41, 0x18};
    static constexpr unsigned char clear[] = {0x48, 0x89, 0x5C, 0x24, 8, 0x57, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0x79, 0x70};
    if (std::memcmp(image_ + kGetPresentation, presentation, sizeof presentation) ||
        std::memcmp(image_ + kGetPlayerViews, views, sizeof views) ||
        std::memcmp(image_ + kClearCinematicViews, clear, sizeof clear) ||
        !Capture(garageView_) || garageView_.group > 4) return false;
    presentation_ = Presentation();
    return presentation_ != 0;
}

bool NativeCamera::RestoreGarageView() {
    const auto base = reinterpret_cast<std::uintptr_t>(image_);
    const auto director = Read<std::uintptr_t>(base + kDirectorGlobal);
    if (!presentation_ || Presentation() != presentation_ || director != garageView_.director ||
        !director || Read<std::uintptr_t>(director) != base + kDirectorVtable) return false;

    const auto groups = Read<std::uintptr_t>(director + 0x1A8);
    const auto count = Count(groups, Read<std::uintptr_t>(director + 0x1B0), kGroupSize);
    const auto depth = Read<std::size_t>(director + 0x1F0);
    const auto group = garageView_.group;
    if (group < 0 || static_cast<std::size_t>(group) >= count || count > 32 || !depth || depth > 32 ||
        Read<std::uintptr_t>(groups + group * kGroupSize + 0x30) != garageView_.previousCamera)
        return false;
    const auto* current = reinterpret_cast<const int* (*)(std::uintptr_t)>(image_ + kGetGroup)(director + 0x1D0);
    const auto active = Read<std::uintptr_t>(director + 0x228);
    if (!current || !active) return false;
    const bool savedView = *current == group && active == garageView_.previousCamera;
    if (!savedView && Read<std::uintptr_t>(active) != base + kCinematicVtable) return false;

    // Mirror States::StopCutscene's presentation cleanup after the owned component
    // has stopped, then reactivate the saved driving group on the same director.
    NativeShared views;
    __try {
        reinterpret_cast<void (*)(std::uintptr_t, NativeShared*)>(image_ + kGetPlayerViews)(presentation_, &views);
        if (!views.object) return false;
        reinterpret_cast<void (*)(std::uintptr_t)>(image_ + kClearCinematicViews)(views.object);
    } __finally {
        ReleaseNativeShared(views);
    }
    SetGroup(director, group);
    View restored;
    return Capture(restored) && restored.director == director && restored.group == group &&
        restored.previousCamera == garageView_.previousCamera;
}

} // namespace idle_camera
