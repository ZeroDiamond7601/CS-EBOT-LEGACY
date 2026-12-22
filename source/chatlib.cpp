// 
// Copyright (c) 2003-2021, by HsK-Dev Blog 
// https://ccnhsk-dev.blogspot.com/ 
// 
// And Thank About Yet Another POD-Bot Development Team.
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

ConVar ebot_chat("ebot_chat", "1");

// this function strips 'clan' tags specified below in given string buffer
static void StripTags(char* buffer)
{
    const char* tagOpen[] = { "e[P", "3[P", "E[P", "-=", "-[", "-]", "-}", "-{", "<[", "<]", "[-", "]-", "{-", "}-", "[[", "[", "{", "]", "}", "<", ">", "-", "|", "=", "+", "(" };
    const char* tagClose[] = { "]", "]", "]", "=-", "]-", "[-", "{-", "}-", "]>", "[>", "-]", "-[", "-}", "-{", "]]", "]", "}", "[", "{", ">", "<", "-", "|", "=", "+", ")" };

    for (size_t index = 0; index < ARRAYSIZE_HLSDK(tagOpen); ++index)
    {
        while (char* open = cstrstr(buffer, tagOpen[index]))
        {
            if (open - buffer >= 32)
                break;

            char* close = cstrstr(open + cstrlen(tagOpen[index]), tagClose[index]);
            if (close == nullptr || close - buffer >= 32)
                break;

            const char* tail = close + cstrlen(tagClose[index]);
            cmemmove(open, tail, cstrlen(tail) + 1);
        }
    }

    for (size_t index = 0; index < ARRAYSIZE_HLSDK(tagOpen); ++index)
    {
        char* open = cstrstr(buffer, tagOpen[index]);
        if (open == nullptr || open - buffer >= 32)
            continue;

        const char* tail = open + cstrlen(tagOpen[index]);
        cmemmove(open, tail, cstrlen(tail) + 1);
        char* close = cstrstr(buffer, tagClose[index]);
        if (close != nullptr && close - buffer < 32)
        {
            tail = close + cstrlen(tagClose[index]);
            cmemmove(close, tail, cstrlen(tail) + 1);
        }
    }

    cstrtrim(buffer);
}

static String HumanizeName(const char* name)
{
    char outputName[256]{};
    cstrncpy(outputName, name, sizeof(outputName) - 1);

    if (ChanceOf(75))
        StripTags(outputName);
    else
        cstrtrim(outputName);

    if (ChanceOf(50))
    {
        for (char* c = outputName; *c != 0; ++c)
            *c = static_cast<char>(ctolower(*c));
    }

    return outputName;
}

// this function humanize chat string to be more handwritten
void HumanizeChat(char* buffer)
{
    int length = cstrlen(buffer); // get length of string
    int i;

    // sometimes switch text to lowercase
    if (CRandomInt(1, 2) == 1)
    {
        for (i = 0; i < length; i++)
            buffer[i] = static_cast<char>(ctolower(buffer[i])); // switch to lowercase
    }

    if (length > 15)
    {
        // "length / 2" percent of time drop a character
        if (CRandomInt(1, 100) < (length / 2))
        {
            const int pos = CRandomInt((length / 8), length - (length / 8)); // chose random position in string
            for (i = pos; i < length - 1; i++)
                buffer[i] = buffer[i + 1]; // overwrite the buffer with stripped string

            buffer[i] = 0; // terminate string;
            length--; // update new string length
        }

        // "length" / 4 precent of time swap character
        if (CRandomInt(1, 100) < (length / 4))
        {
            const int pos = CRandomInt((length / 8), ((3 * length) / 8)); // choose random position in string
            const char ch = buffer[pos]; // swap characters
            buffer[pos] = buffer[pos + 1];
            buffer[pos + 1] = ch;
        }
    }

    buffer[length] = 0; // terminate string
}

// this function parses messages from the botchat, replaces keywords and converts names into a more human style
void Bot::PrepareChatMessage(char* text)
{
    if (!ebot_chat.GetBool() || IsNullString(text))
        return;

    cmemset(&m_tempStrings, 0, sizeof(m_tempStrings));

    const auto append = [this](const char* value)
    {
        const size_t length = cstrlen(m_tempStrings);
        snprintf(m_tempStrings + length, sizeof(m_tempStrings) - length, "%s", value);
    };

    char* textStart = text;
    char* pattern = text;

    edict_t* talkEntity = nullptr;

    while (pattern != nullptr)
    {
        // all replacement placeholders start with a %
        pattern = cstrstr(textStart, "%");

        if (pattern != nullptr)
        {
            const int length = pattern - textStart;
            if (length > 0)
            {
                const size_t used = cstrlen(m_tempStrings);
                snprintf(m_tempStrings + used, sizeof(m_tempStrings) - used, "%.*s", length, textStart);
            }

            if (pattern[1] == 0)
            {
                append("%");
                textStart = pattern + 1;
                break;
            }

            pattern++;

            // player with most frags?
            if (*pattern == 'f')
            {
                int highestFrags = -99999; // just pick some start value
                edict_t* entity = nullptr;

                for (const auto& client : g_clients)
                {
                    if (client.index < 0)
                        continue;

                    if (FNullEnt(client.ent))
                        continue;

                    if (!(client.flags & CFLAG_USED) || client.ent == pev->pContainingEntity)
                        continue;

                    const int frags = static_cast<int>(client.ent->v.frags);

                    if (frags > highestFrags)
                    {
                        highestFrags = frags;
                        entity = client.ent;
                    }
                }

                talkEntity = entity;

                if (!FNullEnt(talkEntity))
                    append(HumanizeName(GetEntityName(talkEntity)).GetBuffer());
            }
            // mapname?
            else if (*pattern == 'm')
                append(GetMapName());
            // roundtime?
            else if (*pattern == 'r')
            {
                const int time = static_cast<int>(g_timeRoundEnd - engine->GetTime());
                append(FormatBuffer("%02d:%02d", time / 60, time % 60));
            }
            // chat reply?
            else if (*pattern == 's')
            {
                talkEntity = INDEXENT(m_sayTextBuffer.entityIndex);

                if (!FNullEnt(talkEntity))
                    append(HumanizeName(GetEntityName(talkEntity)).GetBuffer());
            }
            // teammate alive?
            else if (*pattern == 't')
            {
                edict_t* entity = nullptr;

                for (const auto& client : g_clients)
                {
                    if (client.index < 0)
                        continue;

                    if (FNullEnt(client.ent))
                        continue;

                    if (!(client.flags & CFLAG_USED) || !(client.flags & CFLAG_ALIVE) || client.team != m_team || client.ent == pev->pContainingEntity)
                        continue;

                    entity = client.ent;
                    break;
                }

                if (!FNullEnt(entity))
                {
                    if (!FNullEnt(pev->dmg_inflictor) && m_team == GetTeam(pev->dmg_inflictor))
                        talkEntity = pev->dmg_inflictor;
                    else
                        talkEntity = entity;

                    if (!FNullEnt(talkEntity))
                        append(HumanizeName(GetEntityName(talkEntity)).GetBuffer());
                }
                else // no teammates alive...
                {
                    for (const auto& client : g_clients)
                    {
                        if (client.index < 0)
                            continue;

                        if (FNullEnt(client.ent))
                            continue;

                        if (!(client.flags & CFLAG_USED) || client.team != m_team || client.ent == pev->pContainingEntity)
                            continue;

                        entity = client.ent;
                        break;
                    }

                    if (!FNullEnt(entity))
                    {
                        talkEntity = entity;

                        if (!FNullEnt(talkEntity))
                            append(HumanizeName(GetEntityName(talkEntity)).GetBuffer());
                    }
                }
            }
            else if (*pattern == 'e')
            {
                edict_t* entity = nullptr;

                for (const auto& client : g_clients)
                {
                    if (client.index < 0)
                        continue;

                    if (FNullEnt(client.ent))
                        continue;

                    if (!(client.flags & CFLAG_USED) || !(client.flags & CFLAG_ALIVE) || client.team == m_team || client.ent == pev->pContainingEntity)
                        continue;

                    entity = client.ent;
                    break;
                }

                if (!FNullEnt(entity))
                {
                    talkEntity = entity;

                    if (!FNullEnt(talkEntity))
                        append(HumanizeName(GetEntityName(talkEntity)).GetBuffer());
                }
                else // no teammates alive...
                {
                    for (const auto& client : g_clients)
                    {
                        if (client.index < 0)
                            continue;

                        if (FNullEnt(client.ent))
                            continue;

                        if (!(client.flags & CFLAG_USED) || client.team == m_team || client.ent == pev->pContainingEntity)
                            continue;

                        entity = client.ent;
                        break;
                    }

                    if (!FNullEnt(entity))
                    {
                        talkEntity = entity;

                        if (!FNullEnt(talkEntity))
                            append(HumanizeName(GetEntityName(talkEntity)).GetBuffer());
                    }
                }
            }
            else if (*pattern == 'd')
            {
                if (g_gameVersion == CSVER_CZERO)
                {
                    if (CRandomInt(1, 10) < 4)
                        append("cscz");
                    else
                        append("Condition Zero");
                }
                else if (g_gameVersion == CSVER_CSTRIKE || g_gameVersion == CSVER_VERYOLD)
                {
                    if (CRandomInt(1, 10) < 4)
                        append("cs 1.6");
                    else
                        append("Counter-Strike");
                }
                else if (g_gameVersion == HALFLIFE)
                {
                    if (CRandomInt(1, 10) < 4)
                        append("hl");
                    else
                        append("Half-Life");
                }
                else
                    append("this game");
            }
            else if (*pattern == 'v')
            {
                talkEntity = m_lastVictim;

                if (!FNullEnt(talkEntity))
                    append(HumanizeName(GetEntityName(talkEntity)).GetBuffer());
            }

            pattern++;
            textStart = pattern;
        }
    }

    // let the bots make some mistakes...
    char tempString[160]{};
    cstrncpy(tempString, textStart, sizeof(tempString) - 1);
    HumanizeChat(tempString);
    append(tempString);
}

// this function checks is string contain keyword, and generates relpy to it
constexpr size_t ChatReplyCapacity = 256;

bool Bot::CheckKeywords(char* tempMessage, char* reply)
{
    if (!ebot_chat.GetBool() || IsNullString(tempMessage) || reply == nullptr)
        return false;

    ITERATE_ARRAY(g_replyFactory, i)
    {
        if (g_replyFactory[i].replies.IsEmpty())
            continue;
        ITERATE_ARRAY(g_replyFactory[i].keywords, j)
        {
            // check is keyword has occurred in message
            if (cstrstr(tempMessage, g_replyFactory[i].keywords[j].GetBuffer()) != nullptr)
            {
                snprintf(reply, ChatReplyCapacity, "%s", g_replyFactory[i].replies.GetRandomElement().GetBuffer());
                return true;
            }
        }
    }

    // didn't find a keyword? 40% of the time use some universal reply
    if (g_chatFactory.GetElementNumber() > CHAT_NOKW &&
        ChanceOf(40) && !g_chatFactory[CHAT_NOKW].IsEmpty())
    {
        snprintf(reply, ChatReplyCapacity, "%s", g_chatFactory[CHAT_NOKW].GetRandomElement().GetBuffer());
        return true;
    }

    return false;
}

// this function parse chat buffer, and prepare buffer to keyword searching
bool Bot::ParseChat(char* reply)
{
    char tempMessage[512];
    cstrncpy(tempMessage, m_sayTextBuffer.sayText, sizeof(tempMessage) - 1);
    tempMessage[sizeof(tempMessage) - 1] = '\0';

    // text to uppercase for keyword parsing
    for (char* character = tempMessage; *character != '\0'; ++character)
        *character = static_cast<char>(ctoupper(*character));

    return CheckKeywords(tempMessage, reply);
}

// this function sends reply to a player
bool Bot::RepliesToPlayer(void)
{
    if (m_sayTextBuffer.entityIndex != -1 && !IsNullString(m_sayTextBuffer.sayText))
    {
        char text[ChatReplyCapacity];

        if (ParseChat(text))
        {
            PrepareChatMessage(text);
            PushMessageQueue(CMENU_SAY);

            m_sayTextBuffer.entityIndex = -1;
            m_sayTextBuffer.sayText[0] = 0x0;
            m_sayTextBuffer.timeNextChat = engine->GetTime() + m_sayTextBuffer.chatDelay;

            return true;
        }

        m_sayTextBuffer.entityIndex = -1;
        m_sayTextBuffer.sayText[0] = 0x0;
    }

    return false;
}

void Bot::ChatSay(const bool teamSay, const char* text, ...)
{
    // someone is using FakeClientCommand, don't break it.
    if (g_isFakeCommand)
        return;

    if (IsNullString(text))
        return;

    // block looping same message
    if (!IsNullString(m_lastStrings) && cstrcmp(m_lastStrings, text) == 0)
        return;

    edict_t* me = GetEntity();

    // humanize chat
    if (m_lastChatEnt == me)
        return;

    FakeClientCommand(me, "%s \"%s\"", teamSay ? "say_team" : "say", text);
    snprintf(m_lastStrings, sizeof(m_lastStrings), "%s", text);
    m_lastChatEnt = me;
}
