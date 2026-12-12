# IdleCamera

A Forza Horizon 3 mod for FH3 Mod Platform. When your car sits idle in
freeroam, the Autoshow cinematic plays around it. Driving input or movement
ends the cinematic and restores your driving camera.

## Features

- Starts after the car has been idle for a configurable time (default 20 s).
- Plays the original 12-cut Autoshow sequence from your copy of FH3.
- Hides the freeroam HUD during playback and restores it afterwards.
- Reloads the cinematic after driving to another location or changing cars.
- Includes FH3's native replay orbit as an alternate sequence.
- Checks for newer published GitHub releases through FH3 Mod Platform.

## Requirements

- Azimuth with Forza Horizon 3 1.0.125.0.
- [FH3 Mod Platform 1.4.2](https://github.com/Levilente/FH3_ModPlatform/releases/tag/v1.4.2).

## Installation

With Azimuth closed, copy `FH3_IdleCamera.dll` into the launcher's `fh3-mods`
folder and start the game. The DLL prepares the Autoshow sequence and its
freeroam overrides from your installed FH3 archives at startup. The platform
manages the overrides and the stock archives stay intact.

## Settings

Open **Pause > Settings > MODS** and select **FH3 Idle Camera**.

1. **Enable idle camera:** ON by default.
2. **Hide game HUD:** ON by default.
3. **Cinematic sequence:** Autoshow by default. Replay orbit is available as
   an alternative and is used if Autoshow assets could not be prepared.
4. **Idle delay (seconds):** 10 to 60 in steps of five, default 20. Saved in
   `fh3-mods\FH3_IdleCamera.ini`.

The two toggles and the sequence choice reset to their defaults on each launch.

## Known incompatibilities

- Mods that replace the same offline freeroam entity files can prevent Autoshow
  from loading. Check `fh3-mods\platform.log` for the file and its owner.
- Other camera or HUD-hiding mods can compete for control.
- The mod runs offline. DLC transitions and wheel input below the movement
  threshold still need in-game verification.

## Build

Requires Windows x64, Visual Studio C++ Build Tools, CMake, and the FH3 Mod
Platform 1.4.2 SDK.

```powershell
cmake -S . -B build -A x64 -DFH3MOD_INCLUDE_DIR='<path to FH3 Mod Platform>\include'
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

The build produces `build\Release\FH3_IdleCamera.dll`. CMake fetches pinned
miniz and pugixml sources and links both into the DLL.

## License

GPL-3.0. See [LICENSE](LICENSE) and [THIRD-PARTY-NOTICES.txt](THIRD-PARTY-NOTICES.txt).

## Credits

- Author: suderek
- Mod idea: Don Joewon Song
