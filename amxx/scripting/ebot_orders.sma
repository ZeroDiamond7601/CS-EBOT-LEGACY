#include <amxmodx>
#include <ebot>

new orders[33];

public plugin_init()
{
    register_plugin("E-Bot escort example", "1.0", "E-Bot");
    register_srvcmd("ebot_escort", "escort");
}

// Server console command ebot_escort <bot slot> <target slot>
public escort()
{
    new arg[12];
    read_argv(1, arg, charsmax(arg));
    new bot = str_to_num(arg);
    read_argv(2, arg, charsmax(arg));
    if (bot >= 1 && bot <= 32 && ebot_is_ready(bot))
        orders[bot] = ebot_follow_entity(bot, str_to_num(arg));
    return PLUGIN_HANDLED;
}

public ebot_on_move_goal_finished(index, goal, EBotMoveGoalResult:result)
{
    if (orders[index] == goal)
    {
        server_print("Escort %d ended with result %d", goal, _:result);
        orders[index] = 0;
    }
}
