#include <amxmodx>
#include <ebot>

public plugin_init()
{
    register_plugin("E-Bot navigation events", "1.0", "E-Bot");
}

public ebot_on_jump_rejected(index, EBotJumpRejectReason:reason, const Float:landing[3])
{
    server_print("Bot %d rejected jump %d at %.1f %.1f %.1f", index, _:reason, landing[0], landing[1], landing[2]);
}

public ebot_on_breakable_target_changed(index, previousEntity, currentEntity)
{
    server_print("Bot %d changed barricade from %d to %d", index, previousEntity, currentEntity);
}
