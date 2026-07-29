
#include "playerbot/playerbot.h"
#include "UpdateGearAction.h"
#include "playerbot/RandomPlayerbotMgr.h"
#include "playerbot/AiFactory.h"
#include "playerbot/PlayerbotFactory.h"

using namespace ai;

UpdateGearAction::UpdateGearAction(PlayerbotAI* ai, bool manualCommand): Action(ai, "update gear"), manualCommand(manualCommand)
{
    enchants.clear();
}

bool UpdateGearAction::Execute(Event& event)
{
    Player* requester = event.getOwner() ? event.getOwner() : GetMaster();
    ai->TellError(requester, "AICraft gear action executed");

    int32 forcedProgressionLevel = -1;
    if (manualCommand)
    {
        std::string param = event.getParam();
        std::istringstream input(param);
        input >> forcedProgressionLevel;

        if (input.fail() || forcedProgressionLevel < 0 ||
            forcedProgressionLevel >= MAX_GEAR_PROGRESSION_LEVEL)
        {
            ai->TellError(requester, "Usage: gear 0-5");
            return false;
        }
    }

    // Get bot class and spec
    const uint8 cls = bot->getClass();
    uint8 spec = AiFactory::GetPlayerSpecTab(bot);

    // Spec is overridden by bot role
    if (cls == CLASS_WARRIOR)
    {
        if (ai->IsTank(bot))
        {
            spec = 2;
        }
    }
    else if (cls == CLASS_PALADIN)
    {
        if (ai->IsHeal(bot))
        {
            spec = 0;
        }
        else if (ai->IsTank(bot))
        {
            spec = 1;
        }
    }
    else if (cls == CLASS_PRIEST)
    {
        if (ai->IsHeal(bot))
        {
            spec = 1;
        }
    }
    else if (cls == CLASS_SHAMAN)
    {
        if (ai->IsHeal(bot))
        {
            spec = 2;
        }
    }
    else if (cls == CLASS_DRUID)
    {
        if (ai->IsHeal(bot))
        {
            spec = 2;
        }
        else if (ai->IsTank(bot))
        {
            spec = 3;
        }
    }

    // Synchronize all legal class weapon and armor proficiencies.
    // This also fixes older bots created before these skills were initialized.
    PlayerbotFactory factory(bot, bot->GetLevel());
    factory.InitSkills();

    const uint8 avgProgressionLevel = GetMasterAverageProgressionLevel();

    // Clear slots explicitly configured as empty before equipping anything.
    // This is required when replacing a one-hand + off-hand combination
    // with a two-handed weapon.
    for (uint8 slot = 0; slot < SLOT_EMPTY; slot++)
    {
        const uint8 itemProgressionLevel = forcedProgressionLevel >= 0
            ? uint8(forcedProgressionLevel)
            : GetMasterItemProgressionLevel(slot, avgProgressionLevel);

        const int32 configuredItemId =
            sPlayerbotAIConfig.gearProgressionSystemItems
                [itemProgressionLevel][cls][spec][slot];

        if (configuredItemId == 0)
        {
            Item* oldItem =
                bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);

            if (oldItem)
            {
                bot->DestroyItem(
                    oldItem->GetBagSlot(),
                    oldItem->GetSlot(),
                    true);
            }
        }
    }

    // Get gear for the progression level
    for (uint8 slot = 0; slot < SLOT_EMPTY; slot++)
    {
        // Get the master item phase for this slot
        const uint8 itemProgressionLevel = forcedProgressionLevel >= 0
            ? uint8(forcedProgressionLevel)
            : GetMasterItemProgressionLevel(slot, avgProgressionLevel);

        // Retrieve the desired item from the progression levels
        const int32 itemId = sPlayerbotAIConfig.gearProgressionSystemItems[itemProgressionLevel][cls][spec][slot];
        if (itemId >= 0)
        {
            const uint32 pItemId = (uint32)itemId;
            Item* oldItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
            if (oldItem && oldItem->GetEntry() == pItemId)
            {
                continue;
            }

            if (pItemId > 0)
            {
                // Validate the replacement before destroying the currently equipped item.
                uint16 eDest = 0;
                InventoryResult result =
                    RandomPlayerbotMgr::CanEquipUnseenItem(bot, slot, eDest, pItemId);

                if (result == EQUIP_ERR_OK)
                {
                    const uint32 oldItemId =
                        oldItem ? oldItem->GetEntry() : 0;

                    if (oldItem)
                    {
                        bot->DestroyItem(
                            oldItem->GetBagSlot(),
                            oldItem->GetSlot(),
                            true);
                    }

                    Item* pItem =
                        bot->EquipNewItem(eDest, pItemId, true);

                    if (pItem)
                    {
                        pItem->SetOwnerGuid(bot->GetObjectGuid());
                        EnchantItem(pItem);
                    }
                    else
                    {
                        std::ostringstream ss;
                        ss << "EquipNewItem failed: item="
                           << pItemId
                           << " slot=" << uint32(slot)
                           << " dest=" << eDest;

                        ai->TellError(requester, ss.str());

                        // Restore the previous equipped item so the
                        // bot is never left with an empty slot.
                        if (oldItemId > 0)
                        {
                            uint16 restoreDest = 0;
                            InventoryResult restoreResult =
                                RandomPlayerbotMgr::CanEquipUnseenItem(
                                    bot,
                                    slot,
                                    restoreDest,
                                    oldItemId);

                            if (restoreResult == EQUIP_ERR_OK)
                            {
                                Item* restoredItem =
                                    bot->EquipNewItem(
                                        restoreDest,
                                        oldItemId,
                                        true);

                                if (restoredItem)
                                {
                                    restoredItem->SetOwnerGuid(
                                        bot->GetObjectGuid());
                                }
                                else
                                {
                                    ai->TellError(
                                        requester,
                                        "Failed to restore old item");
                                }
                            }
                            else
                            {
                                std::ostringstream restoreError;
                                restoreError
                                    << "Old item restore rejected: item="
                                    << oldItemId
                                    << " slot=" << uint32(slot)
                                    << " result="
                                    << uint32(restoreResult);

                                ai->TellError(
                                    requester,
                                    restoreError.str());
                            }
                        }
                    }
                }
                else
                {
                    const ItemPrototype* proto = sObjectMgr.GetItemPrototype(pItemId);

                    std::ostringstream ss;
                    ss << "Equip failed: item=" << pItemId;

                    if (proto)
                    {
                        ss << " name=" << proto->Name1;
                    }

                    ss << " slot=" << uint32(slot)
                       << " result=" << uint32(result)
                       << " dest=" << eDest;

                    ai->TellError(requester, ss.str());
                }
            }
        }
        else
        {
            std::ostringstream ss;
            ss << "Missing configuration for AiPlayerbot.GearProgressionSystem." << std::to_string(itemProgressionLevel) << "." << std::to_string(cls) << "." << std::to_string(spec) << "." << std::to_string(slot);
            ai->TellError(requester, ss.str());
        }

    }

    return true;
}

bool UpdateGearAction::isUseful()
{
    if (!sPlayerbotAIConfig.gearProgressionSystemEnabled)
    {
        return false;
    }

    Player* master = GetMaster();
    if (!master || !master->isRealPlayer() || !bot->IsInGroup(master))
    {
        return false;
    }

    if (manualCommand)
    {
        return bot->GetLevel() >= DEFAULT_MAX_LEVEL;
    }

    return sRandomPlayerbotMgr.IsRandomBot(bot) &&
        bot->GetLevel() >= DEFAULT_MAX_LEVEL;
}

uint8 UpdateGearAction::GetProgressionLevel(uint32 itemLevel)
{
    uint8 itemProgressionLevel = 0;
    for (uint8 progressionLevel = 1; progressionLevel < MAX_GEAR_PROGRESSION_LEVEL; progressionLevel++)
    {
        const uint32 minIlvl = sPlayerbotAIConfig.gearProgressionSystemItemLevels[progressionLevel][0];
        const uint32 maxIlvl = sPlayerbotAIConfig.gearProgressionSystemItemLevels[progressionLevel][1];
        if (itemLevel >= minIlvl && itemLevel < maxIlvl)
        {
            itemProgressionLevel = progressionLevel;
            break;
        }
    }

    return itemProgressionLevel;
}

uint8 UpdateGearAction::GetMasterAverageProgressionLevel()
{
    return GetProgressionLevel(ai->GetEquipGearScore(ai->GetMaster(), false, false));
}

uint8 UpdateGearAction::GetMasterItemProgressionLevel(uint8 slot, uint8 avgProgressionLevel)
{
    // If checking weapons or ranged weapons use the average item lvl
    if (slot == EQUIPMENT_SLOT_MAINHAND ||
        slot == EQUIPMENT_SLOT_OFFHAND || 
        slot == EQUIPMENT_SLOT_RANGED || 
        slot == EQUIPMENT_SLOT_TRINKET1 ||
        slot == EQUIPMENT_SLOT_TRINKET2 ||
        slot == EQUIPMENT_SLOT_BODY ||
        slot == EQUIPMENT_SLOT_TABARD)
    {
        return avgProgressionLevel;
    }
    else
    {
        uint32 itemLevel = 0;
        const Item* item = GetMaster()->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
        if (item)
        {
            itemLevel = item->GetProto()->ItemLevel;
        }

        uint8 itemProgressionLevel = GetProgressionLevel(itemLevel);

        /*
        // TO DO: Check if a player has a item with low item lvl in purpose even if he is on a different progression level
        // Use average progression level if the item progression level is lower than the average progression level
        if (itemProgressionLevel < averageProgressionLevel)
        {
            itemProgressionLevel = averageProgressionLevel;
        }
        */

        return itemProgressionLevel;
    }
}

void UpdateGearAction::EnchantItem(Item* item)
{
    if (item)
    {
        int tab = AiFactory::GetPlayerSpecTab(bot);
        uint32 tempId = uint32((uint32)bot->getClass() * (uint32)10);
        uint8 spec = tempId += (uint32)tab;

        if (enchants.empty())
        {
            auto result = WorldDatabase.PQuery("SELECT class, spec, spellid, slotid FROM ai_playerbot_enchants");
            if (result)
            {
                do
                {
                    Field* fields = result->Fetch();

                    EnchantTemplate pEnchant;
                    pEnchant.ClassId = fields[0].GetUInt8();
                    pEnchant.SpecId = fields[1].GetUInt8();
                    pEnchant.SpellId = fields[2].GetUInt32();
                    pEnchant.SlotId = fields[3].GetUInt8();
                    enchants.push_back(pEnchant);
                } 
                while (result->NextRow());
            }
        }

        for (const auto& enchant : enchants)
        {
            if (enchant.ClassId == bot->getClass() && enchant.SpecId == spec)
            {
                ai->EnchantItemT(enchant.SpellId, enchant.SlotId, item);
            }
        }
    }
}