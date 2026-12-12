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
- Python 3 for the Autoshow installer.

## Installation

Extract the release ZIP and close Azimuth. In PowerShell, run the installer
with the folder that contains `azimuth.exe`:

```powershell
.\Install.ps1 -GameFolder 'F:\fh3port-windows'
```

If Azimuth stores FH3 elsewhere, also pass `-GameMount '<path to the FH3 Mount folder>'`.
The installer builds the camera and freeroam assets from the installed game
and copies them alongside the DLL in `fh3-mods`. The ZIP contains the mod
and the preparation scripts. The stock game archives stay intact.

For replay orbit alone, copy `fh3-mods\FH3_IdleCamera.dll` from the ZIP into
your launcher's `fh3-mods` folder.

## Settings

Open **Pause > Settings > MODS** and select **FH3 Idle Camera**.

1. **Enable idle camera:** ON by default.
2. **Hide game HUD:** ON by default.
3. **Cinematic sequence:** Autoshow by default with the assets installed.
   Replay orbit is available as an alternative and is used by a DLL-only install.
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

The build produces `build\Release\FH3_IdleCamera.dll`. The installer uses
`prepare-garage.ps1` and `prepare-garage-entities.py` to generate the optional
Autoshow assets locally.

## License

GPL-3.0. See [LICENSE](LICENSE) and [THIRD-PARTY-NOTICES.txt](THIRD-PARTY-NOTICES.txt).

## Credits

- Author: suderek
- Mod idea: Don Joewon Song
