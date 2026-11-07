#pragma once
#include "inventory/InventoryDomain.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <unordered_map>
#include <vector>

namespace mistland::inventory {

// Authorized from real game configuration. Each value corresponds to the
// cost of unlocking ONE successive slot, starting at firstUnlockedSlots.
// No implicit VIP, premium currency or server-online-time rewards.
struct CapacityExpansionPolicy {
    Container target = Container::Bag;
    std::size_t firstUnlockedSlots = 0;
    std::uint32_t materialDefinitionId = 0;
    std::vector<std::uint32_t> materialCostPerSlot;
    bool approved = false;
};

class CapacityExpansionCatalog final {
public:
    bool Register(CapacityExpansionPolicy policy, const Catalog& items);
    const CapacityExpansionPolicy* Find(Container target) const;
    // Reference only: exact IDs/cost tiers from legacy otherconfig.xml.
    // Explicit gameplay cap is mandatory; returned policy is unapproved.
    static std::optional<CapacityExpansionPolicy> LegacyReference(
        Container target, std::size_t firstUnlockedSlots,
        std::size_t maxUnlockedSlots);
private:
    std::unordered_map<std::uint8_t, CapacityExpansionPolicy> entries_;
};

// Still ONE inventory aggregate, ONE revision and ONE future DB transaction.
// There is no separate capacity database or simulated resource balance.
struct CapacityExpansionPlan {
    Error error = Error::InvalidState;
    State candidate;
    Container target = Container::Bag;
    std::size_t beforeSlots = 0;
    std::size_t afterSlots = 0;
    std::uint32_t materialDefinitionId = 0;
    std::uint64_t consumedMaterialQuantity = 0;
    bool changed = false;
    bool Ok() const { return error == Error::None; }
};

class InventoryCapacity final {
public:
    // Validates the full cost of every requested slot before consuming.
    // Materials always come from the bag, including storage expansions.
    // Permission to modify this character's bag is checked by the server
    // executor. Never expose direct policy registration to player RPCs.
    static CapacityExpansionPlan PrepareExpand(
        const State& inventory, const Catalog& items,
        const CapacityExpansionCatalog& policies, Container target,
        std::size_t requestedSlots, std::uint64_t expectedRevision,
        std::int64_t nowUnix);
};

} // namespace mistland::inventory
