/**
    This plugin can be used for common player customizations
 */

#include "ScriptMgr.h"
#include "Player.h"
#include "Pet.h"
#include "Config.h"
#include "Formulas.h"
#include "Chat.h"
#include "CommandScript.h"
#include "Group.h"
#include "Unit.h"
#include "World.h"
#include "WorldPacket.h"

bool GainHonorGuardEnable = true;
bool GainHonorGuardAnnounceModule = true;
bool GainHonorGuardOnGuardKill = true;
bool GainHonorGuardOnEliteKill = true;
bool GainHonorGuardOnGuardKillAnnounce = true;
bool GainHonorGuardOnEliteKillAnnounce = true;
bool GainHonorRateEnable = true;
float GainHonorRate = 1.0;
bool SplitInGroup = false;

// Players can opt out with .honorguard off; kept per character in character_settings (needs EnablePlayerSettings = 1)
static std::string const GainHonorGuardSettingSource = "mod-gain-honor-guard";

static bool IsOptedOut(Player* player)
{
    return player->GetPlayerSetting(GainHonorGuardSettingSource, 0).IsEnabled();
}

class GainHonorGuardConfig : public WorldScript
{
public:
    GainHonorGuardConfig() : WorldScript("GainHonorGuardConfig") {}

    void OnBeforeConfigLoad(bool reload) override
    {
        if (!reload)
        {
            // Load Configuration Settings
            SetInitialWorldSettings();
        }
    }

    // Load Configuration Settings
    void SetInitialWorldSettings()
    {
        GainHonorGuardEnable = sConfigMgr->GetOption<bool>("GainHonorGuard.Enable", true);
        GainHonorGuardAnnounceModule = sConfigMgr->GetOption<bool>("GainHonorGuard.Announce", true);

        //Gain Honor Settings
        GainHonorGuardOnGuardKill = sConfigMgr->GetOption<bool>("GainHonorGuard.GainHonorOnGuardKill", false);
        GainHonorGuardOnEliteKill = sConfigMgr->GetOption<bool>("GainHonorGuard.GainHonorOnEliteKill", false);

        //Announce honor gained
        GainHonorGuardOnGuardKillAnnounce = sConfigMgr->GetOption<bool>("GainHonorGuard.GainHonorOnGuardKillAnnounce", false);
        GainHonorGuardOnEliteKillAnnounce = sConfigMgr->GetOption<bool>("GainHonorGuard.GainHonorOnEliteKillAnnounce", false);

        //Honor Rate
        GainHonorRateEnable = sConfigMgr->GetOption<bool>("GainHonorGuard.GainHonorRateEnable", false);
        GainHonorRate = abs(sConfigMgr->GetOption<float>("GainHonorGuard.GainHonorRate", 1.0));

        //Group Split
        SplitInGroup = sConfigMgr->GetOption<bool>("GainHonorGuard.SplitInGroup", false);
    }
};

class GainHonorGuardAnnouce : public PlayerScript
{

public:

    GainHonorGuardAnnouce() : PlayerScript("GainHonorGuard") {}

    void OnPlayerLogin(Player* player) override 
    {

        // Announce Module
        if (GainHonorGuardEnable)
        {
            if (GainHonorGuardAnnounceModule)
            {
                ChatHandler(player->GetSession()).SendSysMessage("This server is running the |cff4CFF00GainHonorGuard |rmodule. Type .honorguard off to opt out.");
            }
        }
    }
};

class GainHonorGuard : public PlayerScript
{

public:

    GainHonorGuard() : PlayerScript("GainHonorGuard") {}

    void OnPlayerCreatureKill(Player* player, Creature* killed)  override
    {
        RewardHonor(player, killed);
    }

    void OnPlayerCreatureKilledByPet(Player* player, Creature* killed) override
    {
        RewardHonor(player, killed);
    }

    void AddHonorToPlayer(Player* player, Creature* killed, const int groupsize, const uint8 v_level)
    {
        if (IsOptedOut(player))
            return;

        player->UpdateHonorFields();

        // Determine the amount
        const uint8 k_level = player->GetLevel();
        // WHE: no honor for gray kills, and less for lower levels, as for players (Player::RewardHonor)
        const uint8 k_grey = Acore::XP::GetGrayLevel(k_level);
        if (v_level <= k_grey)
            return;
        float honor_f = std::ceil(Acore::Honor::hk_honor_at_level_f(k_level) * (v_level - k_grey) / (k_level - k_grey));

        // count the number of playerkills in one day
        player->ApplyModUInt32Value(PLAYER_FIELD_KILLS, 1, true);
        // and those in a lifetime
        player->ApplyModUInt32Value(PLAYER_FIELD_LIFETIME_HONORABLE_KILLS, 1, true);
        player->UpdateAchievementCriteria(ACHIEVEMENT_CRITERIA_TYPE_EARN_HONORABLE_KILL);
        player->UpdateAchievementCriteria(ACHIEVEMENT_CRITERIA_TYPE_HK_CLASS, killed->getClass());
        player->UpdateAchievementCriteria(ACHIEVEMENT_CRITERIA_TYPE_HK_RACE, killed->getRace());
        player->UpdateAchievementCriteria(ACHIEVEMENT_CRITERIA_TYPE_HONORABLE_KILL_AT_AREA, player->GetAreaId());
        player->UpdateAchievementCriteria(ACHIEVEMENT_CRITERIA_TYPE_HONORABLE_KILL, 1, 0, killed);

        //A Gang beatdown of an enemy rewards less honor
        if (groupsize > 1)
            honor_f /= groupsize;

        // apply honor multiplier from aura (not stacking-get highest)
        AddPct(honor_f, player->GetMaxPositiveAuraModifier(SPELL_AURA_MOD_HONOR_GAIN_PCT));
        

        //Custom Gain Honor Rate
        if (GainHonorRateEnable)
        {
            honor_f *= GainHonorRate;
        }
        else
        {
            honor_f *= sWorld->getRate(RATE_HONOR);
        }

        //sLog->outError("%u: gained honor with a rate: %0.2f", player->GetGUID(), sWorld->getRate(RATE_HONOR));

        // Convert Honor Back to an int to add to player
        int32 honor = int32(honor_f);

        //Not sure if this works.
        WorldPacket data(SMSG_PVP_CREDIT, 4 + 8 + 4);
        data << honor;

        // add honor points to player
        player->ModifyHonorPoints(honor);

        player->ApplyModUInt32Value(PLAYER_FIELD_TODAY_CONTRIBUTION, honor, true);

        //announce to player if honor was gained
        if (GainHonorGuardOnGuardKill && killed->ToCreature()->IsGuard() && GainHonorGuardOnGuardKillAnnounce)
        {
            std::ostringstream ss;
            ss << "You have been awarded |cff4CFF00{} |rHonor.";
            ChatHandler(player->GetSession()).PSendSysMessage(ss.str().c_str(), honor);
        }
        else if (GainHonorGuardOnEliteKill && killed->ToCreature()->isElite() && GainHonorGuardOnEliteKillAnnounce)
        {
            std::ostringstream ss;
            ss << "You have been awarded |cffFF8000{} |rHonor.";
            ChatHandler(player->GetSession()).PSendSysMessage(ss.str().c_str(), honor);
        }
    }

    //Reward Honor from either a Guard (creature 32768 flag) or Elite kill.
    void RewardHonor(Player* player, Creature* killed)
    {
        // WHE: the pet-kill hook also runs for creatures' pets and totems (no player) and for player victims
        if (!player || !killed)
            return;
        if (!GainHonorGuardEnable || !player->IsAlive() || player->InArena() || player->HasAura(SPELL_AURA_PLAYER_INACTIVE))
            return;
        if (killed->HasAuraType(SPELL_AURA_NO_PVP_CREDIT))
            return;
        if ((!GainHonorGuardOnGuardKill || !killed->ToCreature()->IsGuard()) && (!GainHonorGuardOnEliteKill || !killed->ToCreature()->isElite()))
            return;

        const int groupsize = GetNumInGroup(player); //Determine if it was a gang beatdown
        const uint8 v_level = killed->GetLevel();


        if (SplitInGroup && player->GetGroup())
            player->GetGroup()->DoForAllMembers([&](Player* groupMember)
                {
                    AddHonorToPlayer(groupMember, killed, groupsize, v_level);
                });
        else
            AddHonorToPlayer(player, killed, groupsize, v_level);
    }

    // Get the player's group size
    int GetNumInGroup(Player* player)
    {
        int numInGroup = 1;
        const Group *group = player->GetGroup();
        if (group)
        {
            Group::MemberSlotList const& groupMembers = group->GetMemberSlots();
            numInGroup = groupMembers.size();
        }
        return numInGroup;
    }
};


using namespace Acore::ChatCommands;

class GainHonorGuardCommand : public CommandScript
{
public:
    GainHonorGuardCommand() : CommandScript("GainHonorGuardCommand") {}

    ChatCommandTable GetCommands() const override
    {
        static ChatCommandTable commandTable =
        {
            { "honorguard", HandleHonorGuard, SEC_PLAYER, Console::No },
        };
        return commandTable;
    }

    // .honorguard on|off|status: whether guard and elite kills give this character honor and honorable kills.
    // The WHEOptions add-on (WHE-common) matches the reply: keep its wording.
    static bool HandleHonorGuard(ChatHandler* handler, Optional<std::string_view> argument)
    {
        Player* player = handler->GetPlayer();
        if (argument == "on" || argument == "off")
            player->UpdatePlayerSetting(GainHonorGuardSettingSource, 0, argument == "on" ? 0 : 1);
        else if (argument && argument != "status")
        {
            handler->SendSysMessage("Usage: .honorguard on|off|status");
            return true;
        }

        handler->PSendSysMessage("Honor from guard and elite kills is {} for you.", IsOptedOut(player) ? "off" : "on");
        return true;
    }
};

void AddGainHonorGuardScripts()
{
    new GainHonorGuardCommand();
    new GainHonorGuardConfig();
    new GainHonorGuardAnnouce();
    new GainHonorGuard();
}
