#pragma once

#include <amxx_api.h>

// Private, in-process ABI between matching x86 builds. Both sides run on the
// GoldSrc server thread. Bump the export and version if the layout or IDs change.
namespace EBotBridge
{
constexpr unsigned Version = 1;

#define EBOT_AMXX_NATIVES(X) \
	X(is_ebot_running, 0, 0, 0) \
	X(get_ebot_version, 0, 0, 0) \
	X(is_user_ebot, 1, 1, 0) \
	X(ebot_sees_enemy, 1, 1, 0) \
	X(ebot_sees_entity, 1, 1, 0) \
	X(ebot_sees_friend, 1, 1, 0) \
	X(ebot_get_enemy, 1, 1, 0) \
	X(ebot_get_entity, 1, 1, 0) \
	X(ebot_get_friend, 1, 1, 0) \
	X(ebot_set_enemy, 2, 2, 0) \
	X(ebot_set_entity, 2, 2, 0) \
	X(ebot_set_friend, 2, 2, 0) \
	X(ebot_get_enemy_distance, 1, 1, 0) \
	X(ebot_get_entity_distance, 1, 1, 0) \
	X(ebot_get_friend_distance, 1, 1, 0) \
	X(ebot_set_look_at, 2, 2, 0) \
	X(ebot_get_current_process, 1, 1, 0) \
	X(ebot_get_remembered_process, 1, 1, 0) \
	X(ebot_get_current_process_time, 1, 1, 0) \
	X(ebot_get_remembered_process_tym, 1, 1, 0) \
	X(ebot_set_current_process, 4, 4, 0) \
	X(ebot_force_current_process, 2, 2, 0) \
	X(ebot_finish_current_process, 1, 1, 0) \
	X(ebot_override_current_process, 4, 6, 0) \
	X(ebot_get_override_process_id, 1, 1, 0) \
	X(ebot_has_override_checks, 1, 1, 0) \
	X(ebot_has_override_look_ai, 1, 1, 0) \
	X(ebot_force_fire_weapon, 2, 2, 0) \
	X(ebot_look_at_around, 1, 1, 0) \
	X(ebot_call_new_round, 1, 1, 0) \
	X(ebot_set_ignore_user, 1, 2, 0) \
	X(ebot_is_user_ignored, 1, 1, 0) \
	X(ebot_get_user_waypoint, 1, 1, -1) \
	X(ebot_is_user_owner, 1, 1, 0) \
	X(ebot_is_user_in_game, 1, 1, 0) \
	X(ebot_is_user_alive, 1, 1, 0) \
	X(ebot_is_enemy_reachable, 1, 1, 0) \
	X(ebot_set_enemy_reachable, 1, 2, 0) \
	X(ebot_is_stuck, 1, 1, 0) \
	X(ebot_get_stuck_time, 1, 1, 0) \
	X(ebot_get_ammo, 2, 2, 0) \
	X(ebot_get_ammo_in_clip, 1, 1, 0) \
	X(ebot_get_current_weapon, 1, 1, 0) \
	X(ebot_select_knife, 1, 1, 0) \
	X(ebot_select_best_weapon, 1, 1, 0) \
	X(ebot_is_slow_think, 1, 1, 0) \
	X(ebot_set_slow_think, 1, 2, 0) \
	X(ebot_is_zombie, 1, 1, 0) \
	X(ebot_set_zombie, 1, 2, 0) \
	X(ebot_is_alive, 1, 1, 0) \
	X(ebot_set_alive, 1, 2, 0) \
	X(ebot_get_waypoint_number, 0, 0, 0) \
	X(ebot_get_waypoint_origin, 2, 2, 0) \
	X(ebot_get_waypoint_flags, 2, 2, 0) \
	X(ebot_get_waypoint_radius, 2, 2, 0) \
	X(ebot_get_waypoint_mesh, 2, 2, 0) \
	X(ebot_get_waypoint_connections, 3, 3, 0) \
	X(ebot_get_waypoint_con_flags, 3, 3, 0) \
	X(ebot_get_waypoint_gravity, 2, 2, 0) \
	X(ebot_move_to, 2, 3, 0) \
	X(ebot_move_out, 2, 3, 0) \
	X(ebot_find_path_to, 2, 2, 0) \
	X(ebot_find_shortest_path_to, 2, 2, 0) \
	X(ebot_get_current_waypoint, 1, 1, -1) \
	X(ebot_get_goal_waypoint, 1, 1, -1) \
	X(ebot_set_current_waypoint, 2, 2, 0) \
	X(ebot_set_goal_waypoint, 2, 2, 0) \
	X(ebot_get_camp_waypoint, 1, 1, -1) \
	X(ebot_get_mesh_waypoint, 1, 1, -1) \
	X(ebot_can_follow_path, 1, 1, 0) \
	X(ebot_follow_path, 1, 1, 0) \
	X(ebot_stop_following_path, 1, 1, 0) \
	X(ebot_shift_path, 1, 1, 0) \
	X(ebot_clear_path, 1, 1, 0) \
	X(ebot_get_path, 1, 2, -1) \
	X(ebot_get_path_length, 1, 1, 0) \
	X(ebot_is_node_reachable, 2, 2, 0) \
	X(ebot_find_nearest_waypoint, 2, 2, -1) \
	X(ebot_find_farest_waypoint, 2, 2, -1) \
	X(ebot_find_nearest_waypoint_ent, 3, 3, -1) \
	X(ebot_get_waypoint_distance, 2, 2, -1) \
	X(ebot_is_valid_waypoint, 1, 1, 0) \
	X(ebot_is_matrix_ready, 0, 0, 0) \
	X(ebot_is_camping, 1, 1, 0) \
	X(ebot_register_enemy_entity, 1, 1, 0) \
	X(ebot_unregister_enemy_entity, 1, 1, 0) \
	X(ebot_clear_entity_list, 0, 0, 0) \
	X(ebot_register_laser_hazard, 3, 4, 0) \
	X(ebot_update_laser_hazard, 3, 4, 0) \
	X(ebot_remove_laser_hazard, 1, 1, 0) \
	X(ebot_set_entity_breakable_rule, 1, 2, 0) \
	X(ebot_get_entity_breakable_rule, 1, 1, 0) \
	X(ebot_set_behavior_profile, 1, 2, 0) \
	X(ebot_get_behavior_profile, 1, 1, 0) \
	X(ebot_get_api_version, 0, 0, 0) \
	X(ebot_has_capability, 1, 1, 0) \
	X(ebot_is_ready, 1, 1, 0) \
	X(ebot_set_move_goal, 4, 4, 0) \
	X(ebot_clear_move_goal, 1, 2, 0) \
	X(ebot_get_move_goal, 2, 2, 0) \
	X(ebot_follow_entity, 4, 4, 0) \
	X(ebot_get_breakable_target, 1, 1, 0) \
	X(ebot_get_blocking_hazard, 3, 3, 0) \
	X(ebot_get_navigation_mode, 1, 1, 0) \
	X(ebot_find_fallback_waypoint, 3, 3, -1) \
	X(ebot_is_position_reachable, 2, 2, -1) \
	X(ebot_get_travel_cost, 2, 2, -1082130432) \
	X(ebot_register_avoid_zone, 4, 4, 0) \
	X(ebot_remove_avoid_zone, 1, 1, 0) \
	X(ebot_set_platform_expiry, 2, 2, 0)

enum class NativeId : unsigned
{
#define NATIVE_ID(name, required, maximum, failure) name,
	EBOT_AMXX_NATIVES(NATIVE_ID)
#undef NATIVE_ID
	Count
};

enum class Event : unsigned
{
	Spawn, Process, Stuck, Ready, Goal, Breakable, Hazard, Jump,
	ReloadStarted, ReloadInterrupted, ReloadFinished, Count
};

struct Host
{
	Amxx::Cell* (*address)(Amxx::Vm*, Amxx::Cell);
	int (*findScript)(const Amxx::Vm*);
	void (*emit)(Event, int bot, int first, int second, Amxx::Cell* point);
	void (*disconnected)();
};

struct Core
{
	Amxx::Cell (*invoke)(NativeId, Amxx::Vm*, Amxx::Cell*);
	void (*clearScripts)();
	void (*detach)();
};

using Connect = const Core* (*)(unsigned version, unsigned nativeCount, const Host*);
constexpr const char* ConnectSymbol = "EBot_ConnectBridgeV1";
}
