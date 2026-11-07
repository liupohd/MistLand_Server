#include "inventory/ItemRewardPlanner.h"
#include "inventory/EquipmentRolls.h"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numeric>
#include <utility>
#include <vector>

namespace mistland::inventory {
namespace {

constexpr std::uint32_t MaxOpeningsPerCommand = 64;
constexpr std::size_t MaxGiftPrizes = 128;
RewardUsePlan Deny(Error error) {
    RewardUsePlan result;
    result.error = error;
    return result;
}
bool Product(std::uint64_t a, std::uint64_t b, std::uint64_t& result) {
    if (b && a > std::numeric_limits<std::uint64_t>::max() / b)
        return false;
    result = a * b;
    return true;
}
bool Credit(RewardUsePlan& plan, ResourceType resource,
            std::uint64_t unit, std::uint32_t quantity) {
    std::uint64_t total = 0;
    if (!Product(unit, quantity, total)) return false;
    if (total) plan.credits.push_back({resource, total});
    return true;
}
bool IsGift(UseFamily family) {
    return family == UseFamily::FixedGift ||
           family == UseFamily::RandomGift ||
           family == UseFamily::SelectGift;
}
bool AllowsPrize(const GiftPrize& prize, const ItemUseAuthority& authority) {
    return authority.AllowsProfession(prize.professionRestriction);
}

Error PlanNorex(RewardUsePlan& result, const ItemEffectIntent& effect) {
    if (effect.legacyParams[0] <= 0) return Error::InvalidAmount;
    const auto amount = static_cast<std::uint64_t>(effect.legacyParams[0]);
    ResourceType resource = ResourceType::BoundCoin;
    // Original NorexItem direct-add effects. Paid/vip/unlimited cards
    // remain blocked until explicitly redesigned.
    switch (effect.legacyEffectId) {
        case 1: resource = ResourceType::Experience; break;
        case 2: resource = ResourceType::BoundCoin; break;
        case 22: resource = ResourceType::LingJing; break;
        case 23: resource = ResourceType::MoJing; break;
        case 24: resource = ResourceType::Coin; break;
        default: return Error::RequiresSubsystem;
    }
    if (!Credit(result, resource, amount, effect.actualQuantity))
        return Error::RewardOverflow;
    return Error::None;
}
bool ValidPrize(const GiftPrize& prize, UseFamily family,
                const Catalog& items, const EquipmentCatalog& equipment,
                const EquipmentRollCatalog& rolls) {
    if (prize.definitionId == 0 || prize.quantity == 0)
        return false;
    const Definition* item = items.Find(prize.definitionId);
    if (!item) return false;
    if (prize.binding != GiftBinding::InheritOrBound &&
        prize.binding != GiftBinding::ExplicitPrizeBinding)
        return false;
    if (family == UseFamily::RandomGift && prize.weight == 0)
        return false;
    if (family != UseFamily::RandomGift && prize.weight != 0)
        return false;
    if (item->kind == Kind::Equipment) {
        const EquipmentDefinition* spec = equipment.Find(prize.definitionId);
        return item->maxStack == 1 && spec && spec->approved &&
               rolls.Find(prize.definitionId) &&
               prize.equipmentMode == EquipmentGiftMode::IssueUnidentified;
    }
    return prize.equipmentMode == EquipmentGiftMode::Unapproved;
}

// Equipment gift rewards and world drops use the SAME approved factory.
// Item identity and unidentified metadata are never built by a second path.
Error AppendPrize(RewardUsePlan& result, const GiftPrize& prize,
                  bool boxBound, const Catalog& catalog,
                  const EquipmentCatalog& equipment,
                  const EquipmentRollCatalog& rolls,
                  ItemIdAllocator& ids, std::int64_t nowUnix) {
    const Definition* definition = catalog.Find(prize.definitionId);
    if (!definition) return Error::InvalidDefinition;
    const bool bound = prize.binding == GiftBinding::ExplicitPrizeBinding
        ? prize.bound : (boxBound || prize.bound);
    if (definition->kind == Kind::Equipment) {
        if (prize.equipmentMode != EquipmentGiftMode::IssueUnidentified ||
            !equipment.Find(prize.definitionId) ||
            !rolls.Find(prize.definitionId))
            return Error::RequiresSubsystem;
        for (std::uint32_t i = 0; i < prize.quantity; ++i) {
            if (result.issuedItems.size() >= MaxContainerSlots)
                return Error::NoSpace;
            UnidentifiedEquipmentResult issued =
                EquipmentRollDomain::MakeUnidentified(
                    catalog, equipment, rolls, prize.definitionId,
                    bound, 0, nowUnix, ids);
            if (!issued.Ok()) return Error::InvalidItem;
            result.issuedItems.push_back(std::move(issued.item));
        }
        return Error::None;
    }
    if (prize.equipmentMode != EquipmentGiftMode::Unapproved)
        return Error::InvalidDefinition;
    std::uint32_t remaining = prize.quantity;
    while (remaining) {
        if (result.issuedItems.size() >= MaxContainerSlots)
            return Error::NoSpace;
        Item item;
        item.instanceId = ids.NextInstanceId();
        item.definitionId = prize.definitionId;
        item.quantity = std::min(remainder, definition->maxStack);
        item.bound = bound;
        result.issuedItems.push_back(std::move(item));
        remainder -= result.issuedItems.back().quantity;
    }
    return Error::None;
}

Error AppendGiftPrizes(RewardUsePlan& result, const GiftDefinition& gift,
                       const Catalog& catalog,
                       const EquipmentCatalog& equipment,
                       const EquipmentRollCatalog& rolls,
                       const ItemUseAuthority& authority,
                       std::uint32_t quantity, std::uint32_t selectedIndex,
                       bool boxBound, ItemIdAllocator& ids,
                       TrustedRandom& random, std::int64_t nowUnix) {
    if (!quantity || quantity > MaxOpeningsPerCommand)
        return Error::InvalidAmount;
    for (std::uint32_t opening = 0; opening < quantity; ++opening) {
        if (gift.family == UseFamily::FixedGift) {
            for (const GiftPrize& prize : gift.prizes) {
                if (!AllowsPrize(prize, authority)) continue;
                const Error error =
                    AppendPrize(result, prize, boxBound, catalog,
                                equipment, rolls, ids, nowUnix);
                if (error != Error::None) return error;
            }
        } else if (gift.family == UseFamily::SelectGift) {
            if (selectedIndex >= gift.prizes.size())
                return Error::InvalidAmount;
            const GiftPrize& prize = gift.prizes[selectedIndex];
            if (!AllowsPrize(prize, authority))
                return Error::EligibilityDenied;
            const Error error =
                AppendPrize(result, prize, boxBound, catalog,
                                equipment, rolls, ids, nowUnix);
            if (error != Error::None) return error;
        } else if (gift.family == UseFamily::RandomGift) {
            // The legacy GetRandGiftItemList removes each drawn entry's
            // weight within a single opening, then resets for the next box.
            std::vector<std::size_t> eligible;
            std::uint64_t remainingWeight = 0;
            for (std::size_t i = 0; i < gift.prizes.size(); ++i) {
                const auto& prize = gift.prizes[i];
                if (!AllowsPrize(prize, authority)) continue;
                if (prize.weight > std::numeric_limits<std::uint64_t>::max() -
                                   remainingWeight)
                    return Error::InvalidAmount;
                remainingWeight += prize.weight;
                eligible.push_back(i);
            }
            if (eligible.size() < gift.drawsPerOpening)
                return Error::EligibilityDenied;
            for (std::uint32_t draw = 0; draw < gift.drawsPerOpening; ++draw) {
                if (!remainingWeight) return Error::InvalidState;
                const std::uint64_t roll = random.NextBelow(remainingWeight);
                if (roll >= remainingWeight) return Error::InvalidState;
                std::uint64_t offset = roll;
                std::size_t selectedPosition = eligible.size();
                for (std::size_t i = 0; i < eligible.size(); ++i) {
                    const std::uint64_t weight = gift.prizes[eligible[i]].weight;
                    if (offset < weight) {
                        selectedPosition = i;
                        break;
                    }
                    offset -= weight;
                }
                if (selectedPosition == eligible.size())
                    return Error::InvalidState;
                const GiftPrize& selected =
                    gift.prizes[eligible[selectedPosition]];
                const Error error = AppendPrize(result, selected, boxBound, catalog,
                                                equipment, rolls, ids, nowUnix);
                if (error != Error::None) return error;
                remainingWeight -= selected.weight;
                eligible.erase(eligible.begin() +
                    static_cast<std::ptrdiff_t>(selectedPosition));
            }
        } else return Error::RequiresSubsystem;
    }
    return Error::None;
}
} // namespace

bool GiftCatalog::Register(GiftDefinition gift, const Catalog& items,
                           const EquipmentCatalog& equipment,
                           const EquipmentRollCatalog& rolls) {
    if (!gift.boxDefinitionId || !IsGift(gift.family) ||
        gift.prizes.empty() || gift.prizes.size() > MaxGiftPrizes)
        return false;
    const Definition* box = items.Find(gift.boxDefinitionId);
    if (!box || box->kind != Kind::Gift ||
        box->use.family != gift.family)
        return false;
    if (gift.family == UseFamily::RandomGift) {
        if (!gift.drawsPerOpening ||
            gift.drawsPerOpening > gift.prizes.size())
            return false;
    } else if (gift.drawsPerOpening != 0) return false;
    std::uint64_t weight = 0;
    for (const GiftPrize& prize : gift.prizes) {
        if (!ValidPrize(prize, gift.family, items, equipment, rolls))
            return false;
        if (prize.weight > std::numeric_limits<std::uint64_t>::max() - weight)
            return false;
        weight += prize.weight;
    }
    return gifts_.emplace(gift.boxDefinitionId, std::move(gift)).second;
}
const GiftDefinition* GiftCatalog::Find(std::uint32_t id) const {
    auto it = gifts_.find(id);
    return it == gifts_.end() ? nullptr : &it->second;
}

RewardUsePlan ItemRewardPlanner::Prepare(
    const State& inventory, const Catalog& items,
    const EquipmentState& equipped, const EquipmentCatalog& equipment,
    const EquipmentRollCatalog& rolls, const GiftCatalog& gifts,
    const UseTrackingState& tracking,
    Slot slot, const std::string& expectedInstanceId,
    std::uint32_t expectedStackQuantity, std::uint32_t requestQuantity,
    std::uint64_t expectedRevision, const CharacterUseFacts& facts,
    std::uint32_t selectionIndex, const ItemUseAuthority& authority,
    const TrustedEconomyView& economy, ItemIdAllocator& ids,
    TrustedRandom& random) {

    // All slots, including worn IDs, belong to the same character aggregate.
    if (EquipmentDomain::Validate(inventory, equipped, items, equipment) !=
        EquipmentError::None)
        return Deny(Error::InvalidState);

    // Do not consume anything until restrictions/cooldowns have been checked
    // by the same ItemUsePlanner used by all item actions.
    ItemUsePlan use = ItemUsePlanner::Prepare(
        inventory, items, tracking, slot, expectedInstanceId,
        expectedStackQuantity, requestQuantity, expectedRevision,
        facts, authority);
    if (!use.Ok()) return Deny(use.error);

    RewardUsePlan result;
    result.error = Error::None;
    result.originalEffect = use.effect;
    result.candidateInventory = std::move(use.candidateInventory);
    result.candidateTracking = std::move(use.candidateTracking);
    const ItemEffectIntent& effect = result.originalEffect;

    if (effect.family == UseFamily::Norex) {
        const Error rewardError = PlanNorex(result, effect);
        if (rewardError != Error::None) return Deny(rewardError);
    } else if (IsGift(effect.family)) {
        const GiftDefinition* gift = gifts.Find(effect.definitionId);
        if (!gift || gift->family != effect.family)
            return Deny(Error::RequiresSubsystem);
        result.rewardSourceGiftId = effect.definitionId;
        std::uint64_t cost = 0;
        if (!Product(gift->freePremiumCost, effect.actualQuantity, cost))
            return Deny(Error::RewardOverflow);
        if (cost > economy.freePremiumAvailable)
            return Deny(Error::EligibilityDenied);
        if (cost) result.debits.push_back({ResourceType::PremiumFree, cost});
        if (!Credit(result, ResourceType::PremiumFree,
                    gift->freePremiumReward, effect.actualQuantity) ||
            !Credit(result, ResourceType::PremiumBound,
                    gift->boundPremiumReward, effect.actualQuantity) ||
            !Credit(result, ResourceType::BoundCoin,
                    gift->boundCoinReward, effect.actualQuantity))
            return Deny(Error::RewardOverflow);

        const bool boxBound = inventory.bag[slot.index]->bound;
        const Error prizeError = AppendGiftPrizes(
            result, *gift, items, equipment, rolls, authority,
            effect.actualQuantity, selectionIndex, boxBound,
            ids, random, facts.nowUnix);
        if (prizeError != Error::None) return Deny(prizeError);
        // Reject a gift with no eligible prizes and no currency rewards.
        // Otherwise a filtered/misconfigured box could disappear for nothing.
        if (result.issuedItems.empty() && result.credits.empty())
            return Deny(Error::EligibilityDenied);

        // A merged stack can consume its newly issued ID without inserting
        // a row, so compare all grants to worn IDs BEFORE any bag merge.
        for (const Item& issued : result.issuedItems) {
            for (const auto& equippedItem : equipped.worn) {
                if (equippedItem &&
                    equippedItem->instanceId == issued.instanceId)
                    return Deny(Error::DuplicateInstance);
            }
        }

        if (!result.issuedItems.empty()) {
            State available = result.candidateInventory;
            // The gift consumption and all grants constitute ONE change.
            // The intermediate state is never published.
            available.revision = expectedRevision;
            Proposal grants = Domain::GrantBatch(
                available, items, result.issuedItems,
                expectedRevision, facts.nowUnix);
            if (!grants.Ok()) return Deny(grants.error);
            result.candidateInventory = std::move(grants.candidate);
        }
    } else return Deny(Error::RequiresSubsystem);

    // GrantBatch validates bag/storage, and this adds the worn IDs and
    // slot-based equipment progression to the SAME post-grant check.
    if (EquipmentDomain::Validate(result.candidateInventory, equipped,
                                  items, equipment) != EquipmentError::None)
        return Deny(Error::InvalidItem);

    result.changed = true;
    return result;
}
} // namespace mistland::inventory
