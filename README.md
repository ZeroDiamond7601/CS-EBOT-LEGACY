# E-Bot Legacy 1.08 Development

E-Bot is a SyPB-based bot plugin for Counter-Strike 1.6, with support for standard play, deathmatch, and Zombie Mod. The 1.08 development branch builds on the [R13 release](https://github.com/ZeroDiamond7601/CS-EBOT-LEGACY/releases/tag/R13).

## Build

### Linux (32-bit)

Use CMake and a C++ toolchain with 32-bit glibc development libraries. Run these commands from the repository root.

```sh
cmake -S project -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

The build writes `ebot.so` and `ebot_amxx_i386.so` in `project/ebot/`.

### Windows (32-bit)

Open `project/ebot.sln` in Visual Studio with the Windows SDK and C++ Clang tools installed. Build the `Release | x86` solution configuration to produce `ebot.dll` and `ebot_amxx.dll` in `project/ebot_release/`. If `meta list` reports `badf load`, check that the [x86 Visual C++ Redistributable](https://aka.ms/vs/17/release/vc_redist.x86.exe) is installed.

## Install with Metamod

1. Install Metamod for your Counter-Strike server.
2. For a fresh install, extract the `ebot/` folder from `E-BOT.LEGACY.R13.zip` into `cstrike/addons/`. To run this development branch, copy the binary you built into `cstrike/addons/ebot/dlls/`. Keep your configs and waypoints when upgrading an existing install. [Releases](https://github.com/ZeroDiamond7601/CS-EBOT-LEGACY/releases)
3. Add the line for your operating system to `cstrike/addons/metamod/plugins.ini`.

```ini
linux addons/ebot/dlls/ebot.so
win32 addons\ebot\dlls\ebot.dll
```

Restart the server and run `meta list` to verify that eBot loaded. Development builds report `1.08-dev` in `ebot_version`.

### AMX Mod X API

Install the Metamod plugin using the steps above. For servers that use the Pawn API, install the matching bridge from the same build.

1. Keep the eBot entry in `cstrike/addons/metamod/plugins.ini`. Place it before the AMX Mod X entry.
2. Copy `ebot_amxx.dll` on Windows or `ebot_amxx_i386.so` on Linux into `cstrike/addons/amxmodx/modules/`. Replace any older combined eBot binary in that directory.
3. Add `ebot` to `cstrike/addons/amxmodx/configs/modules.ini` and restart the server.
4. Run `meta list` to check the Metamod plugin and `amxx modules` to check the bridge.

E-Bot runs its AI, navigation, waypoint editor and configuration in the Metamod plugin. The optional AMXX bridge provides the Pawn natives and forwards. Install the bridge only in the AMXX modules directory. Keep eBot configuration and waypoints in `cstrike/addons/ebot/`.

Copy [`ebot.inc`](amxx/scripting/include/ebot.inc) into the Pawn compiler's include directory and use `#include <ebot>`. Existing Pawn signatures are unchanged. Use `is_ebot_running()` to check the connection before calling bot controls. When the core is unavailable, the bridge keeps the natives registered and returns their usual failure values.

- Player and entity indices use GoldSrc numbering. Waypoint indices and connection slots start at zero. Missing entity targets return 0 and missing waypoint or path indices return -1.
- Process times are in seconds. A duration of 0 is untimed. A forced process bypasses normal behavior requirements where it can run safely. Processes that depend on a waypoint graph, a live target, or bomb state still require that data.
- Low-level movement and aim requests last 0.2 seconds. For persistent movement, use the API 2 orders below.
- `ebot_get_waypoint_distance` computes the distance through directed links on demand. `ebot_is_matrix_ready` returns false because Legacy uses on-demand searches.

#### Plugin hazards, breakables, profiles, and events

- Register a live beam with `ebot_register_laser_hazard` using the emitter's entity index, world-space endpoints, and a bitmask of the teams it can hurt. Use `ebot_update_laser_hazard` as it moves or changes teams. Set the mask to 0 while it is safe, or call `ebot_remove_laser_hazard` when finished. Registration is per emitter and expires with it or at map change. Plugin hazards work independently of `ebot_avoid_map_lasers`.
- `ebot_set_entity_breakable_rule` overrides the classname lists for one entity. Choose either team, the opposing team, a specific team, or no team. The opposing-team rule uses the player owner's team or the entity's Counter-Strike team field. Use `EBotBreakableDefault` to clear the rule. The normal collision, damage, and health checks still apply when clearing an obstacle.
- `ebot_set_behavior_profile` selects Aggressive, Defensive, or Support for one bot. Aggressive and Defensive use the existing rusher and careful behavior. Support favors routes and local steps with fewer teammates in the way. Profiles persist across rounds for that bot. Set `EBotProfileDefault` to restore its original personality.
- Implement `ebot_on_bot_spawn`, `ebot_on_bot_process_changed`, or `ebot_on_bot_stuck` to respond to events after a bot update. Process changes use the `Process` constants from the include. The stuck forward fires when the bot enters a stuck state.

## Configuration

The server reads `cstrike/addons/ebot/ebot.cfg`. The settings below are the values in the 1.08 development config. [Commented eBot configuration](configs/ebot.cfg)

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
ebot_analyze_optimize_open "0"
ebot_analyze_optimize_spacing "0"
ebot_analyze_starter_waypoints "1"
ebot_analyze_disable_fall_connections "0"
ebot_analyze_max_jump_height "62"
ebot_breakable_health_limit "3000.0"
ebot_breakable_classnames ""
ebot_breakable_enemy_only_classnames ""
ebot_avoid_map_lasers "1"
ebot_profile_t "default"
ebot_profile_ct "default"
ebot_jump_safety "1"
ebot_failure_memory "1"
ebot_smart_ammo "1"
ebot_unlimited_clip "2"
ebot_prediction "1"
ebot_grenade_awareness "1"
ebot_environment "1"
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

### Custom breakable obstacles

Both lists default to empty. Add exact classnames to `ebot.cfg` separated by spaces or commas. In this example either team can attack a blocking mine, and only opponents can attack a sandbag.

```cfg
ebot_breakable_classnames "zp_mine"
ebot_breakable_enemy_only_classnames "sandbag"
```

Bots attack a listed entity when it blocks their movement. Custom entities must be solid and damageable, with positive health at or below `ebot_breakable_health_limit`. For generic classnames such as `info_target`, every entity with that classname is eligible if it meets those conditions.

The enemy-only list takes precedence if a classname appears in both lists. Bots use the player owner's current team when one is available, or the entity's Counter-Strike team field (1 for T, 2 for CT). If the team is unknown or the game mode has no T and CT teams, bots leave enemy-only obstacles alone.

### Behavior profiles

Open **E-Bot Main Menu → 5. Behavior Profiles** or run `ebot profile` in the admin console. The menu applies a profile to current bots on either team or both. For a specific bot, use its player slot.

```cfg
ebot profile 7 defensive
ebot profile t aggressive
ebot profile ct support
ebot profile all mixed
ebot profile all auto
```

Aggressive bots push closer. Defensive bots keep more distance from zombies. Support bots leave space for allies and prioritize nearby threats to teammates. `default` restores the original personality. `mixed` cycles through the three roles. `auto` releases individual overrides and uses `ebot_profile_t` and `ebot_profile_ct`. Team settings accept the same choices except `auto`. The configured mix uses player slot numbers, so sparse teams may have uneven distributions. Admin commands override active script profiles. A new AMXX profile assignment can override the admin choice until the script resets the profile.

### Combat and navigation

- `ebot_smart_ammo` ranks loaded backup guns and controls automatic fire. See the firing controls below.
- `ebot_prediction` uses bounded velocity estimates for pursuit, retreat and aim. The aim adjustment is limited to 24 units. Explicit AMXX aim orders take priority.
- `ebot_grenade_awareness` checks standard HE and flashbang models with up to 1.6 seconds left on the fuse. Bots try to move away from visible predicted impacts within 360 units. The estimate follows the first 0.35 seconds at most and does not simulate bounces. Planting, defusing, using an object and explicit movement controls take priority.
- `ebot_environment` works without avoid waypoints. Bots prefer routes around active player-damaging `trigger_hurt` brushes and check for lava and slime at foot level. If no safe detour is found, bots continue through damage while making progress. Stationary or stalled bots look for a walkable exit. Submerged bots try to surface. Recognized world damage such as burns or crushing prompts a brief escape near the hit location. Scripted movement and explicit path pauses take priority. The shared scan tracks up to 128 damage triggers and 32 grenades every 0.1 seconds. Custom grenade models and scripted damage without a recognized trigger need separate integration.
- `ebot_failure_memory` remembers up to 16 directed failures per bot. Repeated failures within 60 seconds of the last cooldown increase the delay from 4 to 8, 16 and finally 32 seconds. Round and graph resets clear the history.
- `ebot_jump_safety` estimates landing time from gravity, height and speed, checks projected moving-platform bounds and tries nearby linked ledges if the intended landing disappears. The estimate assumes linear platform motion. Waypoint-free bots check local footing without attempting graph-based recovery.

### Firing controls and debugger

With `ebot_smart_ammo 1`, automatic guns can spray within 256 units. From there to 550 units bots spray with at least 10 rounds or an unlimited clip. At longer ranges they use short bursts. Bots tap when they have four rounds or fewer, or up to nine rounds with six or fewer in reserve. Beyond 900 units they also tap with fewer than ten rounds. Recoil, shielding and friendly-fire protection still apply. Set `ebot_smart_ammo 0` to disable the ammo-based timing and backup scoring.

| Clip setting | Behavior |
| --- | --- |
| `ebot_unlimited_clip 0` | Use normal magazine and reload rules, including servers that only replenish reserves. |
| `ebot_unlimited_clip 1` | Assume every CS firearm can fire without reloading, even if its HUD shows zero. Use only if the mod provides unlimited clips for all guns. This setting supplies no ammunition. |
| `ebot_unlimited_clip 2` | Default. Detect three rapid spend/refill cycles while attacking with the same gun and unchanged reserve. Each refill must follow a decrease within 0.25 seconds. Detection expires after two seconds without confirmation. Identical HUD messages alone cannot prove unlimited ammunition. |

Run `ebot debug fire` while spectating a bot, or choose **Navigation diagnostics → 8. Firing debugger**. Repeat to turn it off. Use `ebot debug fire stats` for a console snapshot of all bots. The equivalent waypoint commands are `ebot wp inspect fire` and `ebot wp inspect firestats`.

The display shows bot and target entity numbers, weapon, clip and reserve, clip mode, aim alignment and required threshold, reload state, firing pattern and the latest decision. Zero target means there is no tracked enemy or breakable. A zero threshold means the aim check did not run that tick. `Attack requested` means eBot pressed attack. The game still controls when the weapon fires.

### Map lasers

`ebot_avoid_map_lasers "1"` is enabled by default. Bots check live, damaging `env_laser`, `env_beam`, and `env_lightning` entities with persistent beams. They prefer clear routes and can crouch under a high beam or jump over a low beam when there is enough space and a safe landing. Use `ebot wp status` to see how many active map lasers eBot is tracking. Set the option to `"0"` to disable the checks.

## Waypoint inspection

Use `ebot wp search <flag> [page]` to find waypoint indices. A living in-game eBot admin can use `ebot wp teleport <index>` on a dedicated or listen server. The command checks whether your standing or crouching player hull fits at the waypoint and clears movement velocity on success.

From `ebot menu`, choose **Features → Waypoint Menu → Teleport to Waypoint** to browse and select a destination. Toggle **After action** in the Waypoint Menu to reopen the menu after teleporting, placing a waypoint, changing a flag, or using other waypoint editing actions. The default is **Close menu**. The listen-server SgdWP menu also links to the option.

Choose **Inspect Waypoints** in the Waypoint Menu to print graph status and flag counts to the console, browse by flag, or inspect the nearest waypoint. Each waypoint shows its coordinates, flags, and outgoing links. **Show direction** draws a short arrow for the requesting admin, and **Teleport here** uses the same clearance check as the console command.

### Navigation diagnostics

Open **Waypoint inspection → 5. Navigation diagnostics** or bind a command directly, for example `bind "F8" "ebot wp inspect jumps"`.

| Command | Result |
| --- | --- |
| `ebot wp inspect test` | Select a start and end with `ebot wp route start <index>` and `ebot wp route mark <index>`. The pair must form a directed link on the active graph. The nearest available live bot gets 30 seconds to test it. Read the server console for the result. |
| `ebot wp inspect teams` | Check directed reachability from flagged team starts, respecting human-only and zombie-only restrictions. Report unreachable nodes and camps. Missing start flags prevent that team's check. |
| `ebot wp inspect jumps` | Highlight unsafe landings in red and fragile or expiring support in orange. |
| `ebot wp inspect heat` | Show visit counts and color traffic from green to red. |
| `ebot wp inspect failures` | Show failure counts and the most recent approach for each affected waypoint. |
| `ebot wp inspect watch` | Toggle the live overlay while spectating a bot. |
| `ebot wp inspect stats` | Print bot navigation state, searches, deferrals, visits and failures. |

Traffic history resets when the active graph changes. Normal one-way and two-way connection tools also check for climbable ladder links. Bot updates rotate priority and share a budget of six path searches per update. Repeated graph distance queries use a 128-entry cache keyed by graph revision.

## 1.08 waypoint feature list

### Menus and key binds

Waypoint tools are available from the in-game **Waypoint Menu** and through bindable `ebot wp` console commands. Both use the same permissions, validation, and draft history.

| Menu group | Console commands and actions |
| --- | --- |
| **Draft** | `ebot wp edit` for start, validate, apply, discard, undo, and redo |
| **Selection and editing** | `ebot wp edit select [index]`, `clear-selection`, `snap [index]`, `flag-set <name>`, and `flag-clear <name>` |
| **Area selection** | `ebot wp area mark`, `preview [floor]`, `select`, `floor`, and `reset` |
| **Links** | `ebot wp link inspect [index]`, `connect`, `connect-both`, `disconnect`, `disconnect-both`, and `bridge` |
| **Routes** | `ebot wp route start [index]`, `mark [index]`, and `preview [index]` |
| **Route Recorder** | `ebot wp record` for start, pause, resume, finish, preview, accept, discard, and traversal retry |
| **Optimizer** | `ebot wp optimize preview [open\|corridor\|duplicates\|radius\|links\|all]`, `selected [pass]`, `show [page]`, `accept`, `discard`, and `spacing [on\|off]` |
| **Fill** | `ebot wp fill` for marking the area, choosing a seed, and previewing, applying, or discarding the fill in the draft |

### Dedicated-server waypoint editing

Open `ebot menu` → **Features → Waypoint Menu → Waypoint Draft** on a dedicated or listen server. Start a draft and mark a waypoint to open **Edit marked waypoint and links**. Move or delete waypoints, toggle flags, and connect or disconnect links in one or both directions. Preview link directions or undo and redo an edit. One admin owns the draft at a time. The server clears the draft when the owner disconnects or the active graph changes.

Use `ebot wp edit start`, `place`, `undo`, `redo`, `preview`, `discard`, `validate`, or `apply`. Use `ebot wp edit mark [index]` to select the source and `ebot wp link connect [index]`, `ebot wp link connect-both [index]`, or `ebot wp link preview [index]` for the destination. Omitting the index uses the crosshair, so commands such as `bind "F6" "ebot wp edit mark"` work without typing indices.

`ebot wp edit move [index]` moves the selected waypoint to your current grounded position. `ebot wp edit delete [index]` deletes it and its links. Omit the index to use the marked waypoint. `ebot wp edit flag <name>` toggles a flag on the marked waypoint. Flags that require specialized links or additional data stay with those tools. `ebot wp link disconnect [index]` and `ebot wp link disconnect-both [index]` use the marked source and the specified or aimed destination.

The editor checks clearance and ground support for new or changed walking links. New waypoints need routes to and from the active graph, or to and from the first surviving point on an empty map. Deleting points or links must preserve existing routes between surviving waypoints. **Review and apply** validates and saves the draft before switching bots to the new graph. An unsuccessful validation or save leaves the draft available for correction and the active graph unchanged.

Open **Edit marked waypoint and links → Selection, snap, and bridge** for the remaining edit controls. Toggle aimed waypoints into the selection and choose a flag to set or clear on all of them. Snap checks ground and stance clearance near the marked point. Bridge connects the marked point to the aimed point within 768 map units, inserts supported intermediate waypoints, and checks both directions of every walking link.

**Route Preview** uses a marked start and end. The console reports the shortest route by link count in each direction, including jump, ladder, and drop requirements and any blocked or unchecked links. The preview draws up to 32 links per direction and geometry-checks up to 128. Use an explicit index with `ebot wp route preview [index]` to inspect a different destination.

Each bridge, batch flag operation, accepted route recording, fill, and optimizer preview is one undoable draft edit.

### Area selection

Open **Waypoint Draft → Edit marked waypoint and links → Selection, snap, and bridge → Area selection**. Aim at the map floor and mark two corners with different X and Y coordinates. **Preview box** draws the boundary and reports how many waypoints are inside. **Select waypoints in box** replaces the current selection.

On stacked floors, choose **Select on first corner's floor** to keep waypoints with feet within 18 units of the first corner's elevation. **Preview first corner's floor** and `ebot wp area preview floor` preview that same filter. Starting a third mark begins a new box. Clearing the marked corners keeps the current selection.

Use the selection with batch flags or choose **Optimize selected waypoints** in the optimizer. For example, `ebot wp optimize selected radius` previews radius changes on the current selection. The optimizer captures the selection when the preview starts. Replacement links may use adjacent waypoints outside the selection to preserve routes.

### Waypoint Optimizer

Open `ebot menu` → **Features → Waypoint Menu → Waypoint Optimizer** and choose **Build pruning preview**. The pass checks standing clearance, level ground, and short alternate walking routes. It protects flagged waypoints and endpoints of one-way or special links.

Choose **Show this page in console** to see the details and mark the affected points or links with beams. Removal entries list a retained waypoint and the longest added local detour in map units. Accept the proposed edits, then use **Review and apply** to validate and publish them.

All actions are bindable. For example, `bind "F7" "ebot wp optimize preview"` builds the preview and `ebot wp optimize show 2` shows the second page when available.

Set `ebot_analyze_optimize_open "1"` in the main or map-specific configuration to run open-ground pruning automatically when the analyzer finishes. This mode also protects authored and starter waypoints and reports the number of removals in the server console.

**Choose optimizer pass** also offers straight corridor cleanup, near-duplicate merging, clearance-based radius tuning, and walking link review. **Run all draft passes** combines them in one preview. Corridor and duplicate passes add validated two-way replacements before removing a point. Radius tuning checks the whole area the bot can aim for and increases the radius on ordinary waypoints. Walking link review reports existing links that fail the walking check and suggests possible missing reverse links. Use the link editor to apply a suggestion after checking it on the map.

**Adaptive analyzer spacing** gives the current analyzer wider steps on clear, level ground with open space overhead. Toggle it in the optimizer, bind `ebot wp optimize spacing`, or set `ebot_analyze_optimize_spacing "1"` in the configuration. The setting takes effect at the next analysis and defaults to off.

### Waypoint Fill

Open `ebot menu` → **Features → Waypoint Menu → Waypoint Fill**. Aim at the map floor and mark two opposite corners, then aim inside the area and choose **Seed fill**. The preview explores reachable floor from that seed across server frames. It uses wider spacing on open ground, tests standing and crouching clearance, and reuses nearby compatible waypoints.

The marked rectangle can be up to 1,024 units per side. Fill follows the seed's reachable surface and checks clearance in both directions before making walking links. Seed a separate fill for a different floor or an isolated vent. Include an existing reachable waypoint in the area if you want the fill to join the active graph automatically.

Accept the preview as one undoable draft edit, then use **Review and apply** to publish it. All controls are bindable with `ebot wp fill mark`, `seed`, `preview`, `accept`, and `discard`.

### Route Recorder

Open `ebot menu` → **Features → Waypoint Menu → Route Recorder** on a dedicated or listen server. Start a recording, walk, jump, climb, or step down the route, then choose **Finish and preview**. The recorder creates a draft if needed, uses wider spacing in open areas, keeps turns and changes in stance, checks ground clearance between points, and reuses nearby waypoints on the same reachable surface. Reverse walking links get their own walkability check. Pauses, unsupported airborne movement, noclip, eBot teleports, and large position changes break the route into separate segments.

Accept the recording as one undoable draft edit. Use **Review and apply** in Waypoint Draft to save it. Start or end near an existing waypoint to join the active graph, or connect the recorded segment to it from the draft editor. Each recorder control has a bindable `ebot wp record` command. For example, `bind "F7" "ebot wp record start"` starts a recording.

The preview shows jumps in amber, ladders in green, and drops in magenta. For a ladder, begin and end on solid ground. The recorder adds mount and exit links and checks climbing in each direction against the ladder and nearby geometry. For a drop, step off a ledge without jumping and land on solid ground without taking damage. The recorder checks the landing and stages a one-way link down. Drops are capped at 160 units and may be limited further by server gravity.

To replace the latest jump, ladder, or drop, return to its takeoff, approach, or ledge and run `ebot wp record retry` or choose the retry action in the menu. This keeps the route up to that point and clears the later samples. Saved graphs retain the existing waypoint file layout. Bots continue to use eBot's jump and ladder movement.

## Planned bot behavior for 1.08

### Implementation order

1. **Jump safety field tests.** Verify disappearing and moving platforms on live maps, including a floor far below the gap.
2. **Coordinated zombie pushes.** Assign one zombie to clear a barricade. Others take a reachable side entrance or leave room at the doorway. Reassign the attacker if it gets stuck.
3. **AMXX movement integration test.** Use the new order and target events to send a second zombie around a barricade while the first attacks it.
4. **Human fallback positions.** When a camp is overrun, choose reachable cover with a clear exit and room for another bot. Use map-configured regroup points when available and expose the same selection to AMXX.
5. **Behavior profile field tests.** Compare spacing and teammate coverage in crowded rooms.
6. **AMXX diagnostics testing.** Check hazard, jump and reload events on live maps with overlapping obstacles.

## AMX Mod X bridge API 2

Use the [Pawn include](amxx/scripting/include/ebot.inc) with the matching module. Existing plugins can continue using the previous natives. Check `ebot_get_api_version()` and test combined capability bits with `ebot_has_capability(mask)`. A plugin that also loads on older modules must handle missing natives during AMXX loading before calling any API 2 functions.

| Capability | Usage |
| --- | --- |
| `EBOT_CAP_GOALS` | Check `ebot_is_ready(bot)` before issuing `ebot_set_move_goal` or `ebot_follow_entity`. Pass a radius or follow distance of 1–4096 world units and a positive timeout of at most 3600 seconds. |
| `EBOT_CAP_NAVIGATION` | Query `ebot_get_navigation_mode`, `ebot_get_breakable_target` and `ebot_get_blocking_hazard`. The hazard action can indicate a jump, duck or detour, including a stop. |
| `EBOT_CAP_ZONES` | `ebot_register_avoid_zone` creates a temporary sphere. Use a positive radius up to 8192 units, a T, CT or BOTH hazard mask and a positive duration up to 3600 seconds. Keep the returned positive ID for `ebot_remove_avoid_zone`. Zero means failure. Bots inside can exit. The server supports 64 zones. |
| `EBOT_CAP_PLATFORMS` | `ebot_set_platform_expiry(entity, seconds)` marks a landing unsafe if the platform expires before predicted arrival plus a safety margin. Local step checks use one second. Pass zero on respawn. Up to 128 hints can be tracked. |
| `EBOT_CAP_EVENTS` | Forwards report readiness, goal outcomes, breakable target changes, hazard detection, rejected jumps and reload start, interruption and completion. Return values are ignored. |

Each bot accepts one active order. Keep the positive ID returned by a successful request. A replacement finishes the previous ID with `EBotGoalReplaced`. Only the issuing plugin can call `ebot_clear_move_goal(bot, id)` successfully for that order. Passing the ID prevents stale cancellations. Use `ebot_get_move_goal` to read the destination. Following continues within the requested distance until cancellation, replacement, target loss or timeout. Combat can delay movement. Match completion events by bot and ID. Avoid flooding orders between updates because the completion queue holds 32 results per bot.

The bridge checks for unloaded script owners and retires their orders and temporary registrations. Clear registrations proactively when a plugin stops needing them.

`ebot_is_position_reachable` returns `EBOT_REACH_YES`, `EBOT_REACH_NO` or `EBOT_REACH_UNKNOWN`. `ebot_get_travel_cost` returns graph distance or -1 when unavailable. These directed estimates use nearby waypoints within 512 units and do not predict dynamic obstacles. Waypoint-free maps return unknown. `ebot_find_fallback_waypoint` looks for an unoccupied reachable node farther from the threat with an exit. Check for a negative result and verify cover separately.

Compile [ebot_orders.sma](amxx/scripting/ebot_orders.sma) to try `ebot_escort <bot slot> <target slot>` in the server console. [ebot_diagnostics.sma](amxx/scripting/ebot_diagnostics.sma) demonstrates the jump and barricade callbacks.

| Group | Names |
| --- | --- |
| Goal results | `EBotGoalReached`, `EBotGoalTimedOut`, `EBotGoalUnreachable`, `EBotGoalCancelled`, `EBotGoalReplaced` |
| Hazard actions | `EBotHazardActionNone`, `EBotHazardJump`, `EBotHazardDuck`, `EBotHazardDetour` |
| Navigation modes | `EBotNavNone`, `EBotNavWaypoint`, `EBotNavWaypointFree` |
| Jump rejection reasons | `EBotJumpNoSupport`, `EBotJumpUnsafeDrop` |
| Named zero values | `EBOT_INVALID_GOAL` for a failed goal request and `EBOT_HAZARD_TEAM_NONE` for a registered hazard that affects neither team |

## License and credits

E-Bot Legacy was developed by EfeDursun125 and is distributed under the [MIT License](LICENSE).

[Upstream E-Bot Discord](https://discord.gg/v7PesBamXt) · [Support the original developer](https://www.buymeacoffee.com/efedursun125)
