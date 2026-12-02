//
// Copyright (c) 2003-2009, by Yet Another POD-Bot Development Team.
//
// Permission is hereby granted, free of charge, to any person obtaining a
// copy of this software and associated documentation files (the "Software"),
// to deal in the Software without restriction, including without limitation
// the rights to use, copy, modify, merge, publish, distribute, sublicense,
// and/or sell copies of the Software, and to permit persons to whom the
// Software is furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
// THE SOFTWARE.
//
// $Id:$
//

#include <core.h>

NetworkMsg::NetworkMsg(void)
{
    m_message = NETMSG_UNDEFINED;
    m_state = 0;
    m_bot = nullptr;

    for (auto& message : m_registerdMessages)
        message = NETMSG_UNDEFINED;
}

void NetworkMsg::HandleMessageIfRequired(const int messageType, const int requiredType)
{
    if (messageType > 0 && messageType == m_registerdMessages[requiredType])
        SetMessage(requiredType);
}

void NetworkMsg::Execute(FieldType field, int value, const char* text)
{
    if (m_message == NETMSG_UNDEFINED || m_state >= 9)
        return; // no message or not for bot, return

    const bool expectsString = (m_message == NETMSG_WLIST && m_state == 0) ||
        (m_message == NETMSG_SHOWMENU && m_state == 3) ||
        ((m_message == NETMSG_TEXTMSG || m_message == NETMSG_STATUSICON) && m_state == 1);
    if ((expectsString && (field != FieldType::String || text == nullptr)) ||
        (!expectsString && field != FieldType::Integer && !(m_message == NETMSG_DAMAGE && m_state >= 3)))
    {
        m_message = NETMSG_UNDEFINED;
        return;
    }

    if (m_bot == nullptr && m_message != NETMSG_WLIST && m_message != NETMSG_DEATH &&
        m_message != NETMSG_HLTV && m_message != NETMSG_TEXTMSG)
        return;

   // some needed variables
    static uint8_t r, g, b;
    static uint8_t enabled;

    static int damageArmor, damageTaken, damageBits;
    static int victimIndex;
    static int index, numPlayers;
    static int state, id, clip;

    static WeaponProperty weaponProp;

    // now starts of netmessage execution
    switch (m_message)
    {
    case NETMSG_VGUI:
        // this message is sent when a VGUI menu is displayed.
        if (m_state == 0)
        {
            switch (value)
            {
            case GMENU_TEAM:
                m_bot->m_startAction = CMENU_TEAM;
                break;

            case GMENU_TERRORIST:
            case GMENU_COUNTER:
                m_bot->m_startAction = CMENU_CLASS;
                break;
            }
        }
        break;

    case NETMSG_SHOWMENU:
        // this message is sent when a text menu is displayed.

        if (m_state != 3) // ignore first 3 fields of message
            break;

        {
            const char* x = text;
            if (cstrcmp(x, "#Team_Select") == 0) // team select menu?
                m_bot->m_startAction = CMENU_TEAM;
            else if (cstrcmp(x, "#Team_Select_Spect") == 0) // team select menu?
                m_bot->m_startAction = CMENU_TEAM;
            else if (cstrcmp(x, "#IG_Team_Select_Spect") == 0) // team select menu?
                m_bot->m_startAction = CMENU_TEAM;
            else if (cstrcmp(x, "#IG_Team_Select") == 0) // team select menu?
                m_bot->m_startAction = CMENU_TEAM;
            else if (cstrcmp(x, "#IG_VIP_Team_Select") == 0) // team select menu?
                m_bot->m_startAction = CMENU_TEAM;
            else if (cstrcmp(x, "#IG_VIP_Team_Select_Spect") == 0) // team select menu?
                m_bot->m_startAction = CMENU_TEAM;
            else if (cstrcmp(x, "#Terrorist_Select") == 0) // T model select?
                m_bot->m_startAction = CMENU_CLASS;
            else if (cstrcmp(x, "#CT_Select") == 0) // CT model select menu?
                m_bot->m_startAction = CMENU_CLASS;
        }

        break;

    case NETMSG_WLIST:
        // this message is sent when a client joins the game. All of the weapons are sent with the weapon ID and information about what ammo is used.

        switch (m_state)
        {
        case 0:
        {
            const char* name = text;
            snprintf(weaponProp.className, sizeof(weaponProp.className), "%s", name ? name : "");
            break;
        }

        case 1:
            weaponProp.ammo1 = value; // ammo index 1
            if (weaponProp.ammo1 < 0 || weaponProp.ammo1 >= MAX_AMMO_SLOTS)
                weaponProp.ammo1 = -1;
            break;

        case 2:
            weaponProp.ammo1Max = value; // max ammo 1
            break;

        case 5:
            weaponProp.slotID = value; // slot for this weapon
            break;

        case 6:
            weaponProp.position = value; // position in slot
            break;

        case 7:
            weaponProp.id = value; // weapon ID
            break;

        case 8:
            weaponProp.flags = value; // flags for weapon (WTF???)
            if (weaponProp.id >= 0 && weaponProp.id < ARRAYSIZE_HLSDK(g_weaponDefs))
                g_weaponDefs[weaponProp.id] = weaponProp;
            break;
        }
        break;

    case NETMSG_CURWEAPON:
        // this message is sent when a weapon is selected (either by the bot chosing a weapon or by the server auto assigning the bot a weapon). In CS it's also called when Ammo is increased/decreased

        switch (m_state)
        {
        case 0:
            state = value; // state of the current weapon (WTF???)
            break;

        case 1:
            id = value; // weapon ID of current weapon
            break;

        case 2:
            clip = value; // ammo currently in the clip for this weapon

            if (m_bot != nullptr && id >= 0 && id < Const_MaxWeapons)
            {
                if (state != 0)
                    m_bot->m_currentWeapon = id;
                m_bot->m_ammoInClip[id] = clip;
            }
            break;
        }
        break;

    case NETMSG_AMMOX:
    case NETMSG_AMMOPICK:
        switch (m_state)
        {
        case 0:
            index = value;
            break;
        case 1:
            if (m_bot != nullptr && index >= 0 && index < MAX_AMMO_SLOTS)
                m_bot->m_ammo[index] = value;
            break;
        }
        break;

    case NETMSG_DAMAGE:
        // this message gets sent when the bots are getting damaged.
        switch (m_state)
        {
        case 0:
            damageArmor = value;
            break;

        case 1:
            damageTaken = value;
            break;

        case 2:
            damageBits = value;

            if (m_bot != nullptr && (damageArmor > 0 || damageTaken > 0))
                m_bot->TakeDamage(m_bot->pev->dmg_inflictor, damageTaken, damageArmor, damageBits);
            break;
        }

        break;

    case NETMSG_MONEY:
        // this message gets sent when the bots money amount changes

        if (m_state == 0)
            m_bot->m_moneyAmount = value; // amount of money
        break;

    case NETMSG_STATUSICON:
        switch (m_state)
        {
        case 0:
            enabled = static_cast<uint8_t>(value);
            break;

        case 1:
            if (g_gameVersion != HALFLIFE)
            {
                const char* x = text;
                if (cstrcmp(x, "defuser") == 0)
                    m_bot->m_hasDefuser = (enabled != 0);
                else if (cstrcmp(x, "buyzone") == 0)
                {
                    m_bot->m_inBuyZone = (enabled != 0);
                    m_bot->EquipInBuyzone(0);
                }
                else if (cstrcmp(x, "vipsafety") == 0)
                    m_bot->m_inVIPZone = (enabled != 0);
                else if (cstrcmp(x, "c4") == 0)
                    m_bot->m_inBombZone = (enabled == 2);
            }

            break;
        }
        break;

    case NETMSG_DEATH: // this message sends on death
        switch (m_state)
        {
        case 0:
            break;

        case 1:
            victimIndex = value;
            break;

        case 2:
            if (victimIndex <= 0 || victimIndex > engine->GetMaxClients())
                break;
            edict_t * victim = INDEXENT(victimIndex);
            if (FNullEnt(victim) || !IsValidPlayer(victim))
                break;

            Bot* victimer = g_botManager->GetBot(victim);
            if (victimer != nullptr)
            {
                victimer->m_isAlive = false;
                victimer->DeleteSearchNodes();
            }

            break;
        }
        break;

    case NETMSG_SCREENFADE: // this message gets sent when the Screen fades (Flashbang)
        switch (m_state)
        {
        case 3:
            r = static_cast<uint8_t>(value);
            break;

        case 4:
            g = static_cast<uint8_t>(value);
            break;

        case 5:
            b = static_cast<uint8_t>(value);
            break;

        case 6:
            m_bot->TakeBlinded(Vector(r, g, b), static_cast<uint8_t>(value));
            break;
        }
        break;

    case NETMSG_HLTV: // round restart in steam cs
        switch (m_state)
        {
        case 0:
            numPlayers = value;
            break;

        case 1:
            if (numPlayers == 0 && value == 0)
                RoundInit();
            break;
        }
        break;

    case NETMSG_TEXTMSG:
        if (m_state == 1)
        {
            const char* x = text;
            if (FStrEq(x, "#CTs_Win") ||
                FStrEq(x, "#Bomb_Defused") ||
                FStrEq(x, "#Terrorists_Win") ||
                FStrEq(x, "#Round_Draw") ||
                FStrEq(x, "#All_Hostages_Rescued") ||
                FStrEq(x, "#Target_Saved") ||
                FStrEq(x, "#Hostages_Not_Rescued") ||
                FStrEq(x, "#Terrorists_Not_Escaped") ||
                FStrEq(x, "#VIP_Not_Escaped") ||
                FStrEq(x, "#Escaping_Terrorists_Neutralized") ||
                FStrEq(x, "#VIP_Assassinated") ||
                FStrEq(x, "#VIP_Escaped") ||
                FStrEq(x, "#Terrorists_Escaped") ||
                FStrEq(x, "#CTs_PreventEscape") ||
                FStrEq(x, "#Target_Bombed") ||
                FStrEq(x, "#Game_Commencing") ||
                FStrEq(x, "#Game_will_restart_in"))
            {
                g_roundEnded = true;

                if (GetGameMode() == MODE_BASE)
                {
                    if (FStrEq(x, "#CTs_Win"))
                        g_botManager->SetLastWinner(TEAM_COUNTER); // update last winner for economics

                    if (FStrEq(x, "#Terrorists_Win"))
                        g_botManager->SetLastWinner(TEAM_TERRORIST); // update last winner for economics
                }

                g_waypoint->SetBombPosition(true);
            }
            else if (!g_bombPlanted && FStrEq(x, "#Bomb_Planted"))
            {
                g_bombPlanted = true;
                g_bombSayString = true;
                g_timeBombPlanted = engine->GetTime();
                g_waypoint->SetBombPosition();

                for (const auto& bot : g_botManager->m_bots)
                {
                    if (bot != nullptr && bot->m_isAlive)
                    {
                        bot->DeleteSearchNodes();
                        bot->ResetTasks();
                    }
                }
            }
            else if (m_bot != nullptr)
            {
                if (FStrEq(x, "#Switch_To_BurstFire"))
                {
                    if (m_bot->m_currentWeapon == WEAPON_GLOCK18)
                        m_bot->m_glockBurstMode = BURST_ENABLED;
                    else if (m_bot->m_currentWeapon == WEAPON_FAMAS)
                        m_bot->m_famasBurstMode = BURST_ENABLED;
                }
                else if (FStrEq(x, "#Switch_To_SemiAuto"))
                    m_bot->m_glockBurstMode = BURST_DISABLED;
                else if (FStrEq(x, "#Switch_To_FullAuto"))
                    m_bot->m_famasBurstMode = BURST_DISABLED;
            }
        }
        break;

    case NETMSG_BARTIME:
        if (m_state == 0)
        {
            if (GetGameMode() == MODE_BASE)
            {
                const int x = value;
                if (x > 0)
                    m_bot->m_hasProgressBar = true; // the progress bar on a hud
                else if (x == 0)
                    m_bot->m_hasProgressBar = false; // no progress bar or disappeared
            }
            else
                m_bot->m_hasProgressBar = false;
        }
        break;

    default:
        AddLogEntry(LOG_FATAL, "Network message handler error. Call to unrecognized message id (%d).\n", m_message);
    }
    m_state++; // and finally update network message state
}
