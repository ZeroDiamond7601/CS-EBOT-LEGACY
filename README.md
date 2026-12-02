# E-Bot Legacy R12

E-Bot is a SyPB-based bot plugin for Counter-Strike 1.6, with support for standard play, deathmatch, and Zombie Mod. This fork's `R12-stability` branch builds on [EfeDursun125's Legacy R12 release](https://github.com/EfeDursun125/CS-EBOT-LEGACY/releases/tag/R12).

## What changed in this fork

- Hardened bot creation, disconnects, map changes, and plugin shutdown.
- Added validation around waypoint data, entity slots, bot commands, and engine messages.
- Added waypoint-free navigation for Zombie Mod and a configurable delay between bot joins.

## Build

### Linux (32-bit)

Use CMake and a C++ toolchain with 32-bit glibc development libraries. Run these commands from the repository root.

```sh
cmake -S project -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

The build writes `project/ebot/ebot.so`.

### Windows (32-bit)

Open `project/ebot.sln` in Visual Studio with the Windows SDK and C++ Clang tools installed. Build the `Release | x86` solution configuration to produce `project/ebot_release/ebot.dll`. If `meta list` reports `badf load`, check that the [x86 Visual C++ Redistributable](https://aka.ms/vs/17/release/vc_redist.x86.exe) is installed.

## Install with Metamod

1. Install Metamod for your Counter-Strike server.
2. On a fresh install, copy the upstream R12 `ebot` addon folder into `cstrike/addons/`. On an existing install, keep your configs and waypoint files.
3. Copy the binary built from this branch into `cstrike/addons/ebot/dlls/`.
4. Add the line for your operating system to `cstrike/addons/metamod/plugins.ini`.

```ini
linux addons/ebot/dlls/ebot.so
win32 addons\ebot\dlls\ebot.dll
```

Restart the server and run `meta list` to verify that eBot loaded.

## Configuration

For a fresh install, copy the full config to `cstrike/addons/ebot/ebot.cfg`. [R12-stability config](configs/ebot.cfg)

If you already have a tuned config, merge the settings you want from the examples below and remove the retired `ebot_analyze_create_camp_waypoints` setting. Leave `ebot_password` empty if you do not use password-based admin access, or set a custom password on your server.

- [Bot join delay](configs/ebot-join-delay.cfg) sets the spacing between joins.
- [Waypoint-free Zombie Mod](configs/ebot-waypoint-free.cfg) enables local navigation and disables waypoint downloads and automatic analysis for testing. To apply it to one map, put the settings in `cstrike/maps/<map>_ebot.cfg`.

## Verification

The Windows x86 AddressSanitizer [regression suite](tests/production_safety.cpp) passed. Local Windows HLDS checks covered bot joins and removals, two map changes, and a clean shutdown. A separate run logged 32 bot joins. Linux i386 release and sanitizer builds compiled. Linux runtime testing, sustained full-server play, and the full Zombie Plague Special/AMXX stack remain unverified.

## License and credits

E-Bot Legacy was developed by EfeDursun125 and is distributed under the [MIT License](LICENSE).

[Upstream E-Bot Discord](https://discord.gg/v7PesBamXt) · [Support the original developer](https://www.buymeacoffee.com/efedursun125)
