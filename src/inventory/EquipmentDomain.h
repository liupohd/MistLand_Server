#pragma once
#include "inventory/InventoryDomain.h"
#include "progression/ProgressionDomain.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace mistland::inventory {

// The ELEVEN main slots are the exact Equipment::EQUIPMENT_INDEX positions
// in the legacy server. Special/pet/mount systems own different slots.
enum class EquipmentSlot : std::uint8_t {
    Helmet = 0, Armor = 1, Pants = 2, Boots = 3, Gloves = 4,
    Necklace = 5, Weapon = 6, Ring = 7, Belt = 8, Pendant = 9,
    Bracelet = 10
};
constexpr std::size_t MainEquipmentSlots = 11;
constexpr std::size_t PrimaryEquipmentStats = 7;
constexpr std::size_t MaxRandomEquipmentAffixes = 3;

// Indices correspond to the legacy primary attributes:
// MAXHP, GONGJI, FANGYU, MINGZHONG, SHANBI, BAOJI, JIANREN.
// Bonuses are INTEGER flat stats, not old pay-to-win multipliers.
enum class EquipmentStat : std::uint32_t {
    MaxHealth = 1, Attack = 2, Defense = 3, Accuracy = 4,
    Evasion = 5, Critical = 6, Tenacity = 7
};
using FlatStats = std::array<std::int64_t, PrimaryEquipmentStats>;

// One authoritative stat budget shared by the balance presets and the
// EquipmentCatalog validator. Out-of-budget legacy XML can never bypass
// the preset by registering an oversized approved definition directly.
constexpr std::uint32_t MaxBalancedEquipmentLevel =
    progression::MaxProgressionLevel;
constexpr std::uint64_t MaxCombinedEquipmentBudgetBps = 15000;
constexpr std::uint32_t EquipmentStatBasisPoints = 10000;
inline constexpr FlatStats EquipmentBudgetForLevel(std::uint32_t level) {
    return FlatStats{
        static_cast<std::int64_t>(120 + level * 16),
        static_cast<std::int64_t>(25 + level * 3),
        static_cast<std::int64_t>(25 + level * 3),
        static_cast<std::int64_t>(8 + level / 2),
        static_cast<std::int64_t>(8 + level / 2),
        static_cast<std::int64_t>(4 + level / 3),
        static_cast<std::int64_t>(4 + level / 3)
    };
}

// Original EquipmentManager::AddEquiGridStrengthen is slot-owned.
struct StrengthenTier {
    std::uint16_t level = 0;
    FlatStats bonus{}; // TOTAL slot bonus for this level; no stacking levels.
    std::uint32_t materialDefinitionId = 0;
    std::uint32_t materialQuantity = 0;
    std::uint64_t boundCoinCost = 0;
};
struct SlotStrengthenRules {
    EquipmentSlot slot = EquipmentSlot::Helmet;
    std::vector<StrengthenTier> tiers;
    bool approved = false;
    std::uint32_t referenceLevel = 0;
};
struct EquipmentSetTier {
    std::uint8_t pieces = 0;
    FlatStats bonus{}; // Cumulative bonus at this threshold.
};
struct EquipmentSetRules {
    std::uint32_t setId = 0;
    std::vector<EquipmentSetTier> tiers;
    bool approved = false;
    std::uint32_t referenceLevel = 0;
};
// Only items deliberately approved after legacy XML review may be worn.
// No appearance ID: weapons grant attributes; skins control visuals.
// Original Equipment::GetAttr applies the quality multiplier ONLY to
// base attributes (legacy UpQualityConfig::attr_percent).
// 10,000 bps = 100%. Rates require explicitly approved design values.
struct EquipmentQualityTier {
    std::uint16_t rarity = 0;
    std::uint32_t baseMultiplierBps = 10000;
};

// Independent of the slot progression. Every item keeps its own +level.
struct PieceUpgradeTier {
    std::uint16_t level = 0;
    std::uint32_t baseBonusBps = 0; // CUMULATIVE additive % of base stats.
    std::uint32_t materialDefinitionId = 0;
    std::uint32_t materialQuantity = 0;
    std::uint64_t boundCoinCost = 0;
};

struct EquipmentDefinition {
    std::uint32_t definitionId = 0;
    EquipmentSlot slot = EquipmentSlot::Helmet;
    std::uint16_t legacyType = 0; // Original Equipment::E_TYPE_* 100..110.
    std::uint32_t requiredLevel = 1;
    std::uint16_t maxRarity = 0;
    std::uint16_t maxUpgradeLevel = 0;
    std::uint8_t maxAffixes = 0;
    FlatStats baseFlat{};
    std::array<std::int32_t, PrimaryEquipmentStats> affixCap{};
    bool approved = false;
    std::uint32_t setId = 0;
    std::vector<EquipmentQualityTier> qualityTiers;
    std::vector<PieceUpgradeTier> pieceUpgradeTiers;
};

class EquipmentCatalog final {
public:
    bool Register(EquipmentDefinition definition, const Catalog& itemCatalog);
    const EquipmentDefinition* Find(std::uint32_t definitionId) const;
    bool RegisterStrengthen(SlotStrengthenRules rules, const Catalog& items);
    bool RegisterSet(EquipmentSetRules rules);
    const SlotStrengthenRules* FindStrengthen(EquipmentSlot slot) const;
    const EquipmentSetRules* FindSet(std::uint32_t id) const;
private:
    std::unordered_map<std::uint32_t, EquipmentDefinition> definitions_;
    std::unordered_map<std::uint8_t, SlotStrengthenRules> strengthen_;
    std::unordered_map<std::uint32_t, EquipmentSetRules> sets_;
};

// These are NOT extra inventory slots. The same Item instance moves between
// the existing bag and the character's main equipment positions.
struct EquipmentState {
    std::array<std::optional<Item>, MainEquipmentSlots> worn{};
    // Persisted per character slot, not item; survives replacing equipment.
    std::array<std::uint16_t, MainEquipmentSlots> slotStrengthen{};
};
enum class EquipmentError : std::uint8_t {
    None, InvalidState, MissingDefinition, InvalidSlot, EmptySlot,
    InvalidItem, DuplicateInstance, SnapshotMismatch, Locked,
    RevisionConflict, RevisionExhausted, Expired, LevelRestricted,
    ReincarnationRequired,
    NotIdentified, AlreadyIdentified, NoSpace, InvalidAttributes, StatOverflow,
    MaxLevelReached, InsufficientMaterials, InsufficientFunds
};
struct EquipmentStatSummary {
    EquipmentError error = EquipmentError::InvalidState;
    FlatStats total{};
    std::uint8_t equippedCount = 0;
    bool Ok() const { return error == EquipmentError::None; }
};

// Candidate inventory AND candidate equipment must be committed together
// under the authenticated character's one expected inventory revision.
struct EquipmentProposal {
    EquipmentError error = EquipmentError::InvalidState;
    State candidateInventory;
    EquipmentState candidateEquipment;
    EquipmentStatSummary derivedStats;
    bool changed = false;
    bool Ok() const { return error == EquipmentError::None; }
};

class EquipmentDomain final {
public:
    // Validate a common equipment item held in bag/storage, including
    // unidentified ones. Worn equipment additionally requires identification.
    static EquipmentError ValidateLooseItem(const Item& item,
                                            const Catalog& items,
                                            const EquipmentCatalog& definitions);
    static EquipmentError Validate(const State& inventory,
                                   const EquipmentState& equipment,
                                   const Catalog& items,
                                   const EquipmentCatalog& definitions);
    static EquipmentStatSummary Recalculate(const State& inventory,
                                            const EquipmentState& equipment,
                                            const Catalog& items,
                                            const EquipmentCatalog& definitions);
    // Authorized character level MUST be resolved on the server.
    // A replacement is returned to the vacated bag slot atomically.
    static EquipmentProposal PutOn(const State& inventory,
                                    const EquipmentState& equipment,
                                    const Catalog& items,
                                    const EquipmentCatalog& definitions,
                                    std::size_t bagSlot,
                                    const std::string& expectedInstanceId,
                                    std::uint64_t expectedRevision,
                                    const progression::CharacterProgression&
                                        trustedProgression,
                                    std::int64_t nowUnix);
    // If no bag slot is specified, use the first empty unlocked bag slot.
    static EquipmentProposal TakeOff(const State& inventory,
                                     const EquipmentState& equipment,
                                     const Catalog& items,
                                     const EquipmentCatalog& definitions,
                                     EquipmentSlot slot,
                                     const std::string& expectedInstanceId,
                                     std::uint64_t expectedRevision,
                                     std::optional<std::size_t> targetBagSlot);
};
} // namespace mistland::inventory
