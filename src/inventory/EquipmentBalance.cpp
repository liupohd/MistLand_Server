#include "inventory/EquipmentBalance.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <utility>

namespace mistland::inventory {
namespace {
constexpr std::uint32_t BasisPoints = 10000;
constexpr std::uint32_t PieceBonusPerLevelBps = 200; // +2% each, +20% at +10.
// Rarity probabilities: Common 54%; Uncommon 28%; Rare 12%;
// Epic 5%; Legendary 1%. The sum is exactly 10000.
constexpr std::array<std::uint64_t, 5> RarityWeights{
    5400, 2800, 1200, 500, 100
};
constexpr std::array<std::uint32_t, 5> BaseRarityBps{
    10000, 10500, 11100, 11800, 12600
};
constexpr std::array<std::uint8_t, 5> AffixesPerRarity{
    0, 1, 2, 2, 3
};
// Seven always-available build affixes. Any equipment can be used by any
// class; its stat rolls, not its item ID, define its build potential.
constexpr std::array<std::uint64_t, PrimaryEquipmentStats> AffixWeights{
    26, 22, 20, 10, 8, 8, 6
};

} // namespace

std::optional<StandardEquipmentPreset> EquipmentBalance::BuildStandard(
        EquipmentDefinition base, std::uint32_t upgradeMaterialId,
        const Catalog& items) {
    const Definition* generic = items.Find(base.definitionId);
    const Definition* material = items.Find(upgradeMaterialId);
    if (!generic || generic->kind != Kind::Equipment ||
        generic->maxStack != 1 || !material ||
        material->kind != Kind::Material ||
        base.requiredLevel == 0 || base.requiredLevel > MaxLevel ||
        base.legacyType < 100 || base.legacyType > 110 ||
        static_cast<std::uint32_t>(base.legacyType - 100) !=
            static_cast<std::uint32_t>(base.slot))
        return std::nullopt;

    // All MAIN equipment tiers are aligned to reincarnation endgame
    // thresholds: level 1 training gear; then 100, 200, ..., 900.
    // A reviewed legacy level 43 becomes tier-100 equipment, and 143
    // becomes tier-200. This mapping is explicit, not a silent XML import.
    const std::uint16_t tierLevel =
        MilestoneRequiredLevel(base.requiredLevel);
    if (tierLevel == 0) return std::nullopt;
    base.requiredLevel = tierLevel;

    // Old event gear can have huge stat budgets; cap each base stat and
    // combined share before the approved definition is registered.
    const FlatStats budget = EquipmentBudgetForLevel(base.requiredLevel);
    std::uint64_t totalRelativeBps = 0;
    bool hasPrimaryStat = false;
    for (std::size_t i = 0; i < PrimaryEquipmentStats; ++i) {
        if (base.baseFlat[i] < 0) return std::nullopt;
        base.baseFlat[i] = std::min(base.baseFlat[i], budget[i]);
        hasPrimaryStat = hasPrimaryStat || base.baseFlat[i] > 0;
        const auto relative = static_cast<std::uint64_t>(
            base.baseFlat[i] * BasisPoints / budget[i]);
        totalRelativeBps += relative;
    }
    if (!hasPrimaryStat) return std::nullopt;

    // A piece may have several stats but cannot maximize all of them.
    // 150% combined slot budget also handles event/VIP legacy gear safely.
    if (totalRelativeBps > MaxCombinedEquipmentBudgetBps) {
        for (std::size_t i = 0; i < PrimaryEquipmentStats; ++i)
            base.baseFlat[i] =
                base.baseFlat[i] * static_cast<std::int64_t>(MaxCombinedEquipmentBudgetBps) /
                static_cast<std::int64_t>(totalRelativeBps);
    }

    base.approved = true; // Explicit designer call, never automatic XML import.
    base.maxRarity = MaxRarity;
    base.maxAffixes = MaxRandomEquipmentAffixes;
    base.maxUpgradeLevel = MaxPieceUpgrade;
    base.qualityTiers.clear();
    base.pieceUpgradeTiers.clear();
    EquipmentRollRules rolls;
    rolls.definitionId = base.definitionId;
    rolls.approved = true;

    for (std::uint16_t rarity = 0; rarity <= MaxRarity; ++rarity) {
        rolls.rarities.push_back(RarityRoll{
            rarity, RarityWeights[rarity], AffixesPerRarity[rarity]});
        if (rarity > 0)
            base.qualityTiers.push_back(EquipmentQualityTier{
                rarity, BaseRarityBps[rarity]});
    }
    for (std::size_t i = 0; i < PrimaryEquipmentStats; ++i) {
        const auto cap = static_cast<std::int32_t>(
            std::max<std::int64_t>(1, budget[i] / 6));
        base.affixCap[i] = cap;
        rolls.affixes.push_back(AffixRollRange{
            static_cast<EquipmentStat>(i + 1),
            AffixWeights[i],
            std::max<std::int32_t>(1, cap / 3),
            cap
        });
    }
    const std::uint64_t baseCoinCost =
        std::max<std::uint64_t>(100, base.requiredLevel * 20ULL);
    for (std::uint16_t level = 1; level <= MaxPieceUpgrade; ++level) {
        const std::uint32_t materials =
            static_cast<std::uint32_t>((level + 2) / 3);
        const std::uint64_t levelCost =
            baseCoinCost * level * level;
        base.pieceUpgradeTiers.push_back(PieceUpgradeTier{
            level,
            level * PieceBonusPerLevelBps,
            upgradeMaterialId,
            materials,
            levelCost
        });
    }

    return StandardEquipmentPreset{std::move(base), std::move(rolls)};
}

std::optional<SlotStrengthenRules> EquipmentBalance::BuildSlotStrengthen(
        EquipmentSlot slot, std::uint32_t referenceLevel,
        std::uint32_t materialId, const Catalog& items) {
    const Definition* material = items.Find(materialId);
    const auto index = static_cast<std::size_t>(slot);
    if (referenceLevel == 0 || referenceLevel > MaxLevel ||
        index >= MainEquipmentSlots || !material ||
        material->kind != Kind::Material)
        return std::nullopt;
    // Strengthening follows the slot even when the item is replaced.
    // Each position has ONE preferred stat to prevent an all-stats runaway.
    constexpr std::array<std::size_t, MainEquipmentSlots> PreferredStat{
        0, 2, 2, 4, 3, 1, 1, 5, 0, 6, 5
    };
    const FlatStats budget = EquipmentBudgetForLevel(referenceLevel);
    SlotStrengthenRules result;
    result.slot = slot;
    result.approved = true;
    result.referenceLevel = referenceLevel;
    const std::size_t attribute = PreferredStat[index];
    const std::uint64_t baseCoinCost =
        std::max<std::uint64_t>(60, referenceLevel * 15ULL);
    for (std::uint16_t level = 1; level <= MaxPieceUpgrade; ++level) {
        FlatStats totalBonus{};
        // Additive +1.5% of this stat's budget per level, up to +15%.
        totalBonus[attribute] = budget[attribute] *
            static_cast<std::int64_t>(level * 150) / BasisPoints;
        result.tiers.push_back(StrengthenTier{
            level, totalBonus, materialId,
            static_cast<std::uint32_t>((level + 2) / 3),
            baseCoinCost * level * level
        });
    }
    return result;
}

std::optional<EquipmentSetRules> EquipmentBalance::BuildSet(
        std::uint32_t existingSetId, std::uint32_t referenceLevel) {
    if (existingSetId == 0 || referenceLevel == 0 ||
        referenceLevel > MaxLevel)
        return std::nullopt;
    EquipmentSetRules result;
    result.setId = existingSetId;
    result.approved = true;
    result.referenceLevel = referenceLevel;
    const FlatStats budget = EquipmentBudgetForLevel(referenceLevel);
    // Set tiers are TOTAL bonuses, NOT stackable individual bonuses.
    constexpr std::array<std::uint8_t, 3> Thresholds{2, 4, 6};
    constexpr std::array<std::uint32_t, 3> BonusBps{200, 400, 700};
    for (std::size_t tier = 0; tier < Thresholds.size(); ++tier) {
        FlatStats stats{};
        for (std::size_t i = 0; i < PrimaryEquipmentStats; ++i) {
            stats[i] = budget[i] *
                static_cast<std::int64_t>(BonusBps[tier]) / BasisPoints;
        }
        result.tiers.push_back(EquipmentSetTier{Thresholds[tier], stats});
    }
    return result;
}
} // namespace mistland::inventory
