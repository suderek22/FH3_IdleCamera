#pragma once

#include <array>
#include <string>

namespace idle_camera {

struct GarageAsset {
    const char* entry;
    const char* overridePath;
    std::string bytes;
};

using GarageAssets = std::array<GarageAsset, 4>;
bool PrepareGarageAssets(const wchar_t* mount, GarageAssets& assets, std::string& error);

} // namespace idle_camera
