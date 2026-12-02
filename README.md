# E-Bot Legacy R13

E-Bot is a SyPB-based bot plugin for Counter-Strike 1.6, with support for standard play, deathmatch, and Zombie Mod. R13 carries forward the fixes and waypoint-free navigation from the fork's `R12-stability` branch. [Original Legacy R12 release](https://github.com/EfeDursun125/CS-EBOT-LEGACY/releases/tag/R12)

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

The server reads `cstrike/addons/ebot/ebot.cfg`. The settings below are the values shipped with R13. The full file includes comments for each option. [Commented eBot configuration](configs/ebot.cfg)

<details>
<summary>Show all eBot settings</summary>

```cfg
ebot_version
ebot_quota "10"
ebot_join_delay "0.25"
ebot_buy_weapons "1"
ebot_aim_type "1"
ebot_auto_vacate "1"
ebot_auto_players "-1"
ebot_difficulty "4"
ebot_min_skill "1"
ebot_max_skill "100"
ebot_show_waypoints "0"
ebot_chat "1"
ebot_chat_percent "20"
ebot_stop_bots "0"
ebot_spray_paints "1"
ebot_eco_rounds "1"
ebot_ignore_enemies "0"
ebot_password_key "ebot_pass"
ebot_password ""
ebot_restrict_weapons ""
ebot_force_team "any"
ebot_camp_time_min "16"
ebot_camp_time_max "48"
ebot_name_tag "2"
ebot_use_radio "1"
ebot_chatter_path "radio/bot"
ebot_follow_user_max "2"
ebot_knife_mode "0"
ebot_walk_allow "1"
ebot_fake_ping "0"
ebot_ping_affects_aim "0"
ebot_display_avatar "0"
ebot_save_bot_names "1"
ebot_random_join_quit "0"
ebot_stay_min "120"
ebot_stay_max "3600"
ebot_force_flashlight "0"
ebot_zp_delay_custom "0.0"
ebot_zm_use_flares "1"
ebot_zm_use_grenade_percent "10"
ebot_zm_escape_distance "250"
ebot_zombie_count_as_path_cost "1"
ebot_zombie_escape_mode "0"
ebot_zombie_local_navigation "1"
ebot_zombie_speed_factor "0.54"
ebot_use_old_analyzer "0"
ebot_analyze_auto_start "1"
ebot_analyzer_min_fps "30.0"
ebot_analyze_distance "40"
ebot_analyze_starter_waypoints "1"
ebot_analyze_disable_fall_connections "0"
ebot_analyze_max_jump_height "62"
ebot_breakable_health_limit "3000.0"
ebot_always_use_2d_heuristic "0"
ebot_heuristic_type "-1"
ebot_download_waypoints "1"
ebot_download_waypoints_from "https://github.com/EfeDursun125/EBOT-WP/raw/main"
ebot_waypoint_size "7"
ebot_waypoint_r "0"
ebot_waypoint_g "255"
ebot_waypoint_b "0"
ebot_use_old_jump_method "0"
ebot_has_semiclip "0"
ebot_stuck_detect_height "72.0"
ebot_auto_gamemode "1"
ebot_gamemode "0"
```

</details>

For settings that apply to a single map, use `cstrike/maps/<map>_ebot.cfg`. [Waypoint-free Zombie Mod example](configs/ebot-waypoint-free.cfg)

## License and credits

E-Bot Legacy was developed by EfeDursun125 and is distributed under the [MIT License](LICENSE).

[Upstream E-Bot Discord](https://discord.gg/v7PesBamXt) · [Support the original developer](https://www.buymeacoffee.com/efedursun125)
