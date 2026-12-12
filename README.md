# FH3 Idle Camera

Port of [FH2 IdleCamera](https://github.com/suderek22/FH2_IdleCamera) for the Xbox One build of Forza Horizon 3 (1.0.125.0) running in Azimuth. It loads through [FH3 Mod Platform 1.4.2](https://github.com/Levilente/FH3_ModPlatform/releases/tag/v1.4.2).

In freeroam, enable **FH3 Idle Camera** from the MODS page. The camera starts after the car sits idle for 20 seconds by default. The delay can be set from 10 to 60 seconds in five-second steps and is saved in `FH3_IdleCamera.ini`. Driving input returns the previous camera. The enable switch resets to Off at startup.

- **Replay orbit** uses FH3's car-relative replay shots.
- **Original Autoshow (experimental)** uses FH3's copy of the 12-cut sequence used by the FH2 mod. Prepare the garage assets to make this choice available.
- **Hide game HUD** hides the freeroam HUD while the cinematic is active. It defaults to On for each session.

This development branch is configured for offline play. Keyboard, mouse, and XInput are sampled along with car speed. Wheel controls below the speed threshold still need validation.

## Build and install

Use CMake and an x64 MSVC toolchain. Point `FH3MOD_INCLUDE_DIR` at the `include` folder of an FH3 Mod Platform checkout at tag `v1.4.2`.

```powershell
cmake -S . -B build -A x64 -DFH3MOD_INCLUDE_DIR="path/to/FH3_ModPlatform/include"
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

With Azimuth closed, copy `build/Release/FH3_IdleCamera.dll` into `fh3-mods` beside `azimuth.exe`.

## Prepare the Autoshow sequence

Run the scripts against the `Mount` directory in your FH3 installation. The first extracts and retargets the 71.2-second camera sequence from your own copy of the game. The second adds a dedicated cutscene component to the offline freeroam BXML for Australia, Island, and Mountain. It preserves the stock entity data and leaves the car, audio, and other objects out of the cinematic.

```powershell
.\prepare-garage.ps1 -GameMount "path\to\Opus\Mount"
python .\prepare-garage-entities.py "path\to\Opus\Mount" dist\garage
```

Copy the resulting `dist/garage` folder to `fh3-mods/FH3_IdleCamera/garage` with Azimuth closed. On launch, the platform registers the camera sequence and three freeroam entity files as media overrides. If another mod owns one of those files, the garage option is unavailable and the replay orbit remains usable.

## Verify in game

In freeroam, enable the mod, park, and let the full idle delay elapse. Test both camera modes and the HUD switch. Resume driving during a shot and verify the previous view returns. Check `fh3-mods/platform.log` for the activation, camera restoration, and HUD messages. Test pause, map, event entry, car swaps, and DLC regions before treating the build as a release.

See [THIRD-PARTY-NOTICES.txt](THIRD-PARTY-NOTICES.txt) for the FH3-ANNA research used by this port.
