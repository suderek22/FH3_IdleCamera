#pragma once

#include <windows.h>
#include <cstdint>

namespace idle_camera {

struct NativeShared {
    std::uintptr_t object = 0;
    unsigned char* counter = nullptr;
};

inline void ReleaseNativeShared(NativeShared& shared) {
    if (!shared.counter) return;
    auto** table = *reinterpret_cast<void***>(shared.counter);
    if (InterlockedDecrement(reinterpret_cast<volatile LONG*>(shared.counter + 8)) == 0) {
        reinterpret_cast<void (*)(void*)>(table[0])(shared.counter);
        if (InterlockedDecrement(reinterpret_cast<volatile LONG*>(shared.counter + 12)) == 0)
            reinterpret_cast<void (*)(void*)>(table[1])(shared.counter);
    }
    shared = {};
}

} // namespace idle_camera
