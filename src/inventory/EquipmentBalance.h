#pragma once
#include "inventory/EquipmentRolls.h"

#include <cstdint>
#include <optional>

namespace mistland::inventory {

// Designer-authorized baseline for COMMON equipment only (legacy types
// 100..110). It never invents item IDs or automatically imports XML rows.
// Build explicitly from a reviewed legacy definition + a real material ID.
struct StandardEquipmentPreset {
    EquipmentDefinition equipment;
    EquipmentRollRules rolls;
};

class EquipmentBalance final {
public:
    static constexpr std::uint16_t MaxLevel = 200;
    static constexpr std::uint16_t MaxRarity = 4;
    static constexpr std::uint16_t MaxPieceUpgrade = 10;

    static std::optional<StandardEquipmentPreset> BuildStandard(
        EquipmentDefinition fromLegacy, std::uint32_t upgradeMaterialId,
        const Catalog& items);
    // Existing slot-strengthening and set domains, with restrained default
    // costs/bonuses. No fabricated set/item definitions or IDs.
    static std::optional<SlotStrengthenRules> BuildSlotStrengthen(
        EquipmentSlot slot, std::uint32_t referenceLevel,
        std::uint32_t materialId, const Catalog& items);
    static std::optional<EquipmentSetRules> BuildSet(
        std::uint32_t existingSetId, std::uint32_t referenceLevel);
};
} // namespace mistland::inventory
