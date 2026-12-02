# E-Bot Legacy R13

E-Bot is a SyPB-based bot plugin for Counter-Strike 1.6, with support for standard play, deathmatch, and Zombie Mod. R13 carries forward the fixes and waypoint-free navigation from the fork's `R12-stability` branch. [Original Legacy R12 release](https://github.com/EfeDursun125/CS-EBOT-LEGACY/releases/tag/R12)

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
2. For a fresh install, extract the `ebot/` folder from `E-BOT.LEGACY.R13.zip` into `cstrike/addons/`. For an existing install, replace the plugin binary in `cstrike/addons/ebot/dlls/` and keep your configs and waypoint files. [Releases](https://github.com/ZeroDiamond7601/CS-EBOT-LEGACY/releases)
3. Add the line for your operating system to `cstrike/addons/metamod/plugins.ini`.

```ini
linux addons/ebot/dlls/ebot.so
win32 addons\ebot\dlls\ebot.dll
```

Restart the server and run `meta list` to verify that eBot loaded. `ebot_version` reports `1.07 R13`.

## Configuration

The addon ZIP includes the full config at `ebot/ebot.cfg`. [R13 config](configs/ebot.cfg)

If you already have a tuned config, merge the settings you want from the examples below and remove the retired `ebot_analyze_create_camp_waypoints` setting. Leave `ebot_password` empty if you do not use password-based admin access, or set a custom password on your server.

- [Bot join delay](configs/ebot-join-delay.cfg) sets the spacing between joins.
- [Waypoint-free Zombie Mod](configs/ebot-waypoint-free.cfg) enables local navigation and disables waypoint downloads and automatic analysis for testing. To apply it to one map, put the settings in `cstrike/maps/<map>_ebot.cfg`.

## GitHub Actions and releases

Pushes and pull requests for `R13-stability` build both 32-bit plugins, run the Windows AddressSanitizer checks, and upload both archives as workflow artifacts. Push a tag such as `R13-v1` from this branch to publish a follow-up release.

- `E-BOT.LEGACY.R13.zip` follows the original R12 addon layout, with both binaries in `ebot/dlls/`, the updated `ebot.cfg`, and the bundled configs and waypoints.
- `updated.source.code.zip` contains the `include/`, `project/`, and `source/` directories at the archive root, alongside the updated config, regression test source, README, and license.

## Verification

The Windows x86 AddressSanitizer [regression suite](tests/production_safety.cpp) passed. Local Windows HLDS checks covered bot joins and removals, two map changes, and a clean shutdown. A separate run logged 32 bot joins. Linux i386 release and sanitizer builds compiled. Linux runtime testing, sustained full-server play, and the full Zombie Plague Special/AMXX stack remain unverified.

## License and credits

E-Bot Legacy was developed by EfeDursun125 and is distributed under the [MIT License](LICENSE).

[Upstream E-Bot Discord](https://discord.gg/v7PesBamXt) · [Support the original developer](https://www.buymeacoffee.com/efedursun125)
