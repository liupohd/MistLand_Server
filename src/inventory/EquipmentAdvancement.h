#pragma once
#include "inventory/EquipmentDomain.h"
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace mistland::inventory {
// Approved equipment salvage tables map the legacy Xuantie/Miyin paths to
// item grants. Unknown recycle types remain blocked in ItemLifecycle.
struct SalvageTier {
    std::uint16_t rarity = 0;
    std::uint32_t outputDefinitionId = 0;
    std::uint32_t quantity = 0;
};
struct SalvageRules {
    std::uint32_t equipmentDefinitionId = 0;
    std::uint16_t legacyRecycleType = 0; // 9: Xuantie; 10: Miyin.
    std::vector<SalvageTier> tiers;
    bool approved = false;
};
class EquipmentSalvageCatalog final {
public:
    bool Register(SalvageRules rule, const Catalog& items,
                  const EquipmentCatalog& equipment);
    const SalvageRules* Find(std::uint32_t definitionId) const;
private:
    std::unordered_map<std::uint32_t, SalvageRules> rules_;
};

// Every result is only a candidate. Material debit, slot advancement and
// bound-coin debit must be persisted together with an idempotency ledger.
struct StrengthenPlan {
    EquipmentError error = EquipmentError::InvalidState;
    EquipmentProposal candidate;
    std::uint64_t boundCoinDebit = 0;
    std::uint32_t materialDefinitionId = 0;
    std::uint32_t materialQuantity = 0;
    bool Ok() const { return error == EquipmentError::None; }
};
struct SalvagePlan {
    EquipmentError error = EquipmentError::InvalidState;
    EquipmentProposal candidate;
    std::string consumedInstanceId;
    std::vector<Item> issuedItems;
    bool Ok() const { return error == EquipmentError::None; }
};
enum class PieceLocation : std::uint8_t { Bag = 1, Worn = 2 };
struct PieceUpgradeTarget {
    PieceLocation place = PieceLocation::Bag;
    std::size_t index = 0;
};

class EquipmentAdvancement final {
public:
    // A piece upgrade is stored on the individual Item. Slot strengthening
    // is independent and survives item replacement (PrepareStrengthen).
    static StrengthenPlan PreparePieceUpgrade(
        const State& inventory, const EquipmentState& equipped,
        const Catalog& items, const EquipmentCatalog& equipment,
        PieceUpgradeTarget target, const std::string& expectedInstanceId,
        std::uint64_t expectedRevision, std::int64_t nowUnix,
        std::uint64_t trustedBoundCoinBalance);

    static StrengthenPlan PrepareStrengthen(
        const State& inventory, const EquipmentState& equipped,
        const Catalog& items, const EquipmentCatalog& equipment,
        EquipmentSlot slot, const std::string& expectedInstanceId,
        std::uint64_t expectedRevision, std::int64_t nowUnix,
        std::uint64_t trustedBoundCoinBalance);
    static SalvagePlan PrepareSalvage(
        const State& inventory, const EquipmentState& equipped,
        const Catalog& items, const EquipmentCatalog& equipment,
        const EquipmentSalvageCatalog& salvage,
        std::size_t bagSlot, const std::string& expectedInstanceId,
        std::uint64_t expectedRevision, std::int64_t nowUnix,
        ItemIdAllocator& ids);
};
} // namespace mistland::inventory
