#include "inventory/ItemUsePlanner.h"
#include <algorithm>
#include <cstdint>
#include <limits>
#include <utility>

namespace mistland::inventory {
namespace {
constexpr std::size_t MaxUseTrackingEntries = 4096;
ItemUsePlan Denied(Error error) {
    ItemUsePlan result;
    result.error = error;
    return result;
}
bool ValidTracking(const UseTrackingState& state) {
    if (state.usesTodayByDefinition.size() > MaxUseTrackingEntries ||
        state.cooldownUntilByGroup.size() > MaxUseTrackingEntries)
        return false;
    for (const auto& entry : state.usesTodayByDefinition)
        if (entry.first == 0 || entry.second == 0) return false;
    for (const auto& entry : state.cooldownUntilByGroup)
        if (entry.first == 0 || entry.second < 0) return false;
    return true;
}
} // namespace

ItemUsePlan ItemUsePlanner::Prepare(const State& inventory,
                                   const Catalog& catalog,
                                   const UseTrackingState& tracking,
                                   Slot source, const std::string& expectedInstanceId,
                                   std::uint32_t expectedStackQuantity,
                                   std::uint32_t requestedQuantity,
                                   std::uint64_t expectedRevision,
                                   const CharacterUseFacts& facts,
                                   const ItemUseAuthority& authority) {
    if (inventory.revision != expectedRevision)
        return Denied(Error::RevisionConflict);
    if (inventory.locked) return Denied(Error::Locked);
    if (inventory.revision == std::numeric_limits<std::uint64_t>::max())
        return Denied(Error::RevisionExhausted);
    if (Domain::Validate(inventory, catalog) != Error::None)
        return Denied(Error::InvalidState);
    if (!ValidTracking(tracking) || requestedQuantity == 0 || facts.level == 0 ||
        facts.dayId == 0 || facts.nowUnix < 0 ||
        (tracking.dayId != 0 && facts.dayId < tracking.dayId))
        return Denied(Error::InvalidState);
    if (source.container != Container::Bag ||
        source.index >= inventory.unlockedBagSlots)
        return Denied(Error::InvalidSlot);
    const auto& entry = inventory.bag[source.index];
    if (!entry) return Denied(Error::EmptySource);
    const Item& item = *entry;
    if (expectedInstanceId != item.instanceId ||
        expectedStackQuantity != item.quantity || expectedStackQuantity == 0)
        return Denied(Error::SnapshotMismatch);
    if (item.expiresAtUnix > 0 && item.expiresAtUnix <= facts.nowUnix)
        return Denied(Error::Expired);
    if (item.equipment || requestedQuantity > item.quantity)
        return Denied(Error::InvalidAmount);
    const Definition* def = catalog.Find(item.definitionId);
    if (!def || def->use.family == UseFamily::None)
        return Denied(Error::ActionDenied);
    // Gifts are also eligible ONLY when an authoritative, audited reward
    // executor is installed. The reward planner must commit item+economy as
    // a single operation; no gift can be redeemed through a bare Consume.
    if (def->use.family != UseFamily::Norex &&
        def->use.family != UseFamily::FixedGift &&
        def->use.family != UseFamily::RandomGift &&
        def->use.family != UseFamily::SelectGift)
        return Denied(Error::RequiresSubsystem);
    if (!authority.HasEffectExecutor(def->use.family, def->use.legacyEffectId))
        return Denied(Error::RequiresSubsystem);
    if (!authority.StatusAllowsUse(item.definitionId) ||
        facts.level < def->use.minLevel ||
        !authority.AllowsProfession(def->use.professionRestriction) ||
        !authority.AllowsSex(def->use.sexRestriction))
        return Denied(Error::EligibilityDenied);
    if (requestedQuantity > 1 && !def->use.allowMultiUse)
        return Denied(Error::InvalidAmount);

    UseTrackingState nextTracking = tracking;
    if (nextTracking.dayId != facts.dayId) {
        nextTracking.dayId = facts.dayId;
        nextTracking.usesTodayByDefinition.clear();
    }
    std::uint32_t actual = requestedQuantity;
    if (def->use.dailyLimit != 0) {
        const std::uint32_t used = nextTracking.usesTodayByDefinition[item.definitionId];
        if (used >= def->use.dailyLimit)
            return Denied(Error::DailyLimitReached);
        // Original Norex::Use limits the real used quantity to remaining uses.
        actual = std::min(actual, def->use.dailyLimit - used);
        if (used + actual > def->use.dailyLimit)
            return Denied(Error::DailyLimitReached);
        nextTracking.usesTodayByDefinition[item.definitionId] = used + actual;
    }
    if (def->use.cooldownGroup != 0 && def->use.cooldownSeconds != 0) {
        const auto found = nextTracking.cooldownUntilByGroup.find(def->use.cooldownGroup);
        if (found != nextTracking.cooldownUntilByGroup.end() &&
            facts.nowUnix < found->second)
            return Denied(Error::CooldownActive);
        if (facts.nowUnix > std::numeric_limits<std::int64_t>::max() -
                                static_cast<std::int64_t>(def->use.cooldownSeconds))
            return Denied(Error::InvalidState);
        nextTracking.cooldownUntilByGroup[def->use.cooldownGroup] =
            facts.nowUnix + def->use.cooldownSeconds;
    }
    if (!ValidTracking(nextTracking)) return Denied(Error::InvalidState);
    Proposal consumed = Domain::Consume(inventory, catalog, source, actual,
                                        expectedRevision, facts.nowUnix);
    if (!consumed.Ok()) return Denied(consumed.error);
    ItemUsePlan plan;
    plan.error = Error::None;
    plan.candidateInventory = std::move(consumed.candidate);
    plan.candidateTracking = std::move(nextTracking);
    plan.effect.definitionId = item.definitionId;
    plan.effect.instanceId = item.instanceId;
    plan.effect.family = def->use.family;
    plan.effect.legacyEffectId = def->use.legacyEffectId;
    plan.effect.legacyParams = def->use.legacyParams;
    plan.effect.actualQuantity = actual;
    plan.effect.bound = item.bound;
    plan.changed = true;
    return plan;
}
} // namespace mistland::inventory
