# FH3 Idle Camera

Development port of [FH2 IdleCamera](https://github.com/suderek22/FH2_IdleCamera) for the Xbox One build of Forza Horizon 3 (1.0.125.0) running in Azimuth. It loads through [FH3 Mod Platform 1.4.2](https://github.com/Levilente/FH3_ModPlatform/releases/tag/v1.4.2).

The experimental backend uses FH3's native replay orbit shots in freeroam. Enable **FH3 Idle Camera** in the MODS page after each launch. The delay defaults to 20 seconds and can be set from 10 to 60 seconds in five-second steps. The delay is saved in `FH3_IdleCamera.ini` beside the DLL.

The development build leaves the HUD visible. Keyboard, mouse, and XInput are sampled, along with car speed. Wheel controls below the speed threshold still need validation. The platform is configured to load this mod offline only.

## Build and install

Use CMake and an x64 MSVC toolchain. Point `FH3MOD_INCLUDE_DIR` at the `include` folder of the FH3 Mod Platform checkout at tag `v1.4.2`.

```powershell
cmake -S . -B build -A x64 -DFH3MOD_INCLUDE_DIR="path/to/FH3_ModPlatform/include"
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

With Azimuth closed, copy `build/Release/FH3_IdleCamera.dll` into `fh3-mods` beside `azimuth.exe`. The platform log should show the mod registering, followed by `FH3 orbit development backend ready` once the hooks are enabled. Restart Azimuth after replacing the DLL.

## Garage sequence research

`prepare-garage.ps1 -GameMount <path-to-Opus-Mount>` reads your own FH3 cinematic archive and writes a camera-only scene to `dist/garage`. The script validates the 71.2-second timeline, 12 original cuts, and 26 car bindings. The scene is a research asset. The DLL currently plays the replay orbit through a different camera path.

The FH3 executable maps `States::LoadCutscene`, `PlayCutscene`, and `StopCutscene` to RVAs `0xE218A0`, `0xE1C740`, and `0xE2F2E0` respectively. Their component calls lead to `0x600070`, `0x6036A0`, and `0x608BB0`. These are static findings. A dedicated component lookup, local player binding, scene unloading, and camera restoration must be verified before wiring the garage scene into gameplay.

## In-game validation

Park in freeroam with the game focused. Enable the mod, wait through the configured delay, and press a driving input while the camera is active. Check that the selected driving view returns and that the input reaches the game. Repeat with chase, driver, hood, and bumper cameras, then test opening pause and map, entering an event, changing cars, and losing focus. Check `fh3-mods/platform.log` for the activation and restoration messages.

See [THIRD-PARTY-NOTICES.txt](THIRD-PARTY-NOTICES.txt) for the FH3-ANNA research used by this port.
