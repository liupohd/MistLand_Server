#include "inventory/InventoryCapacity.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <utility>

namespace mistland::inventory {
namespace {
constexpr std::size_t MaxSlotsPerRequest = 32;

bool Supported(Container container) {
    return container == Container::Bag || container == Container::Storage;
}

CapacityExpansionPlan Rejected(Error error) {
    CapacityExpansionPlan result;
    result.error = error;
    return result;
}
// Legacy otherconfig.xml bag_cfg thresholds are indices of the NEW slot.
std::uint32_t LegacyCostPerSlot(Container target, std::size_t index) {
    if (target == Container::Bag) {
        if (index < 120) return 1;
        if (index < 140) return 2;
        if (index < 160) return 3;
        if (index < 180) return 4;
        return 5;
    }
    if (index < 40) return 1;
    if (index < 60) return 2;
    if (index < 80) return 3;
    if (index < 100) return 4;
    return 5;
}
} // namespace

bool CapacityExpansionCatalog::Register(
        CapacityExpansionPolicy policy, const Catalog& items) {
    if (!policy.approved || !Supported(policy.target) ||
        policy.materialDefinitionId == 0 ||
        policy.firstUnlockedSlots > MaxContainerSlots ||
        policy.materialCostPerSlot.empty() ||
        policy.materialCostPerSlot.size() >
            MaxContainerSlots - policy.firstUnlockedSlots)
        return false;
    const Definition* material = items.Find(policy.materialDefinitionId);
    if (!material || material->kind != Kind::Material)
        return false;
    // The old Knapsack::ExtendValidNum obtains one positive material cost
    // for EACH new index, and consumes the total in a single operation.
    for (std::uint32_t quantity : policy.materialCostPerSlot)
        if (quantity == 0) return false;
    return entries_.emplace(
        static_cast<std::uint8_t>(policy.target),
        std::move(policy)).second;
}

const CapacityExpansionPolicy* CapacityExpansionCatalog::Find(
        Container target) const {
    const auto it = entries_.find(static_cast<std::uint8_t>(target));
    return it == entries_.end() ? nullptr : &it->second;
}

std::optional<CapacityExpansionPolicy>
CapacityExpansionCatalog::LegacyReference(
        Container target, std::size_t firstUnlockedSlots,
        std::size_t maxUnlockedSlots) {
    if (!Supported(target) || firstUnlockedSlots >= maxUnlockedSlots ||
        maxUnlockedSlots > MaxContainerSlots)
        return std::nullopt;
    CapacityExpansionPolicy policy;
    policy.target = target;
    policy.firstUnlockedSlots = firstUnlockedSlots;
    policy.materialDefinitionId = target == Container::Bag ? 26914u : 26915u;
    policy.approved = false; // Never activate a legacy policy implicitly.
    policy.materialCostPerSlot.reserve(maxUnlockedSlots - firstUnlockedSlots);
    for (std::size_t slot = firstUnlockedSlots;
         slot < maxUnlockedSlots; ++slot)
        policy.materialCostPerSlot.push_back(LegacyCostPerSlot(target, slot));
    return policy;
}

CapacityExpansionPlan InventoryCapacity::PrepareExpand(
        const State& inventory, const Catalog& items,
        const CapacityExpansionCatalog& policies, Container target,
        std::size_t requestedSlots, std::uint64_t expectedRevision,
        std::int64_t nowUnix) {
    if (inventory.revision != expectedRevision)
        return Rejected(Error::RevisionConflict);
    if (inventory.locked) return Rejected(Error::Locked);
    if (expectedRevision == std::numeric_limits<std::uint64_t>::max())
        return Rejected(Error::RevisionExhausted);
    const Error check = Domain::Validate(inventory, items);
    if (check != Error::None) return Rejected(check);
    if (!Supported(target)) return Rejected(Error::InvalidSlot);
    if (requestedSlots == 0 || requestedSlots > MaxSlotsPerRequest ||
        nowUnix <= 0)
        return Rejected(Error::InvalidAmount);

    const CapacityExpansionPolicy* policy = policies.Find(target);
    if (!policy) return Rejected(Error::ActionDenied);
    const std::size_t original = target == Container::Bag
        ? inventory.unlockedBagSlots : inventory.unlockedStorageSlots;
    const std::size_t policyEnd =
        policy->firstUnlockedSlots + policy->materialCostPerSlot.size();
    // Never silently truncate the request at max capacity: the player
    // should see an explicit failure instead of an unexpected item debit.
    if (original < policy->firstUnlockedSlots || original > policyEnd)
        return Rejected(Error::InvalidState);
    if (requestedSlots > policyEnd - original)
        return Rejected(Error::NoSpace);

    std::uint64_t totalMaterials = 0;
    const std::size_t firstStep = original - policy->firstUnlockedSlots;
    for (std::size_t index = 0; index < requestedSlots; ++index) {
        const std::uint64_t cost =
            policy->materialCostPerSlot[firstStep + index];
        if (cost > std::numeric_limits<std::uint64_t>::max() - totalMaterials)
            return Rejected(Error::InvalidAmount);
        totalMaterials += cost;
    }
    const auto available = Domain::Count(
        inventory, items, Container::Bag,
        policy->materialDefinitionId, nowUnix);
    if (!available) return Rejected(Error::InvalidState);
    if (*available < totalMaterials)
        return Rejected(Error::InvalidAmount);

    // Domain::ConsumeByDefinition spends bound stacks first and preserves
    // price allocation. All changes remain candidates until DB COMMIT.
    Proposal paid = Domain::ConsumeByDefinition(
        inventory, items, policy->materialDefinitionId,
        totalMaterials, expectedRevision, nowUnix);
    if (!paid.Ok() || !paid.changed)
        return Rejected(paid.Ok() ? Error::InvalidState : paid.error);

    State next = std::move(paid.candidate);
    const std::size_t newUnlocked = original + requestedSlots;
    if (target == Container::Bag) {
        if (next.bag.size() < newUnlocked) next.bag.resize(newUnlocked);
        next.unlockedBagSlots = newUnlocked;
    } else {
        if (next.storage.size() < newUnlocked) next.storage.resize(newUnlocked);
        next.unlockedStorageSlots = newUnlocked;
    }
    if (Domain::Validate(next, items) != Error::None)
        return Rejected(Error::InvalidState);
    if (next.revision != expectedRevision + 1)
        return Rejected(Error::InvalidState);

    CapacityExpansionPlan result;
    result.error = Error::None;
    result.changed = true;
    result.candidate = std::move(next);
    result.target = target;
    result.beforeSlots = original;
    result.afterSlots = newUnlocked;
    result.materialDefinitionId = policy->materialDefinitionId;
    result.consumedMaterialQuantity = totalMaterials;
    return result;
}
} // namespace mistland::inventory
