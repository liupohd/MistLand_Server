#pragma once
#include "inventory/EquipmentDomain.h"
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace mistland::inventory {
struct TrustedRandom;

// Weights and stat limits are APPROVED server configuration, never client input.
struct RarityRoll {
    std::uint16_t rarity = 0;
    std::uint64_t weight = 0;
    std::uint8_t affixCount = 0;
};
struct AffixRollRange {
    EquipmentStat stat = EquipmentStat::MaxHealth;
    std::uint64_t weight = 0;
    std::int32_t minValue = 0;
    std::int32_t maxValue = 0;
};
struct EquipmentRollRules {
    std::uint32_t definitionId = 0;
    std::vector<RarityRoll> rarities;
    std::vector<AffixRollRange> affixes;
    bool approved = false;
};
class EquipmentRollCatalog final {
public:
    bool Register(EquipmentRollRules rules, const Catalog& items,
                  const EquipmentCatalog& equipment);
    const EquipmentRollRules* Find(std::uint32_t definitionId) const;
private:
    std::unordered_map<std::uint32_t, EquipmentRollRules> rules_;
};

// Both proposals use the existing EquipmentProposal/InventoryDomain: one
// inventory revision, immutable caller state, no free equipment spawner RPC.
class EquipmentRollDomain final {
public:
    // SERVER-ONLY: caller must authorize the real loot/drop source. No client
    // is allowed to pick definitionId, bound flag or generated instance ID.
    static EquipmentProposal IssueUnidentified(
        const State& bag, const EquipmentState& worn,
        const Catalog& items, const EquipmentCatalog& equipment,
        const EquipmentRollCatalog& rules, std::uint32_t definitionId,
        bool bound, std::int64_t expiresAtUnix, std::uint64_t expectedRevision,
        std::int64_t nowUnix, ItemIdAllocator& idAllocator);

    // Rarity/affixes are rolled ONCE, when identifying the previously issued
    // unidentified item. A second identification request fails; no reroll.
    static EquipmentProposal Identify(
        const State& bag, const EquipmentState& worn,
        const Catalog& items, const EquipmentCatalog& equipment,
        const EquipmentRollCatalog& rules, std::size_t bagSlot,
        const std::string& expectedInstanceId, std::uint64_t expectedRevision,
        std::int64_t nowUnix, TrustedRandom& random);
};
} // namespace mistland::inventory
