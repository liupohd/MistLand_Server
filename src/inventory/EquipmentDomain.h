#pragma once
#include "inventory/InventoryDomain.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>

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

// Only items deliberately approved after legacy XML review may be worn.
// No appearance ID: weapons grant attributes; skins control visuals.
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
};

class EquipmentCatalog final {
public:
    bool Register(EquipmentDefinition definition, const Catalog& itemCatalog);
    const EquipmentDefinition* Find(std::uint32_t definitionId) const;
private:
    std::unordered_map<std::uint32_t, EquipmentDefinition> definitions_;
};

// These are NOT extra inventory slots. The same Item instance moves between
// the existing bag and the character's main equipment positions.
struct EquipmentState {
    std::array<std::optional<Item>, MainEquipmentSlots> worn{};
};
enum class EquipmentError : std::uint8_t {
    None, InvalidState, MissingDefinition, InvalidSlot, EmptySlot,
    InvalidItem, DuplicateInstance, SnapshotMismatch, Locked,
    RevisionConflict, RevisionExhausted, Expired, LevelRestricted,
    NotIdentified, AlreadyIdentified, NoSpace, InvalidAttributes, StatOverflow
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
                                    std::uint32_t trustedCharacterLevel,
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
