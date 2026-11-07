#pragma once
#include "inventory/InventoryDomain.h"
#include <cstdint>
#include <unordered_map>

namespace mistland::progression {

// MistLand's new 100-level-cycle design, NOT a literal formula from the
// legacy game. Eight initial reincarnations can be extended in a reviewed
// future balance revision without touching item identity.
constexpr std::uint16_t LevelsPerReincarnation = 100;
constexpr std::uint8_t MaxReincarnations = 8;
constexpr std::uint16_t MaxProgressionLevel =
    LevelsPerReincarnation * (MaxReincarnations + 1);

enum class EndgameObjective : std::uint8_t {
    FinalStory = 1, FinalDungeon = 2, CycleBoss = 4
};
constexpr std::uint8_t RequiredEndgameMask =
    static_cast<std::uint8_t>(EndgameObjective::FinalStory) |
    static_cast<std::uint8_t>(EndgameObjective::FinalDungeon) |
    static_cast<std::uint8_t>(EndgameObjective::CycleBoss);

// This is SERVER-PERSISTED character data. Quest/dungeon/boss systems are
// the ONLY authorized writers of endgameMask and must bind evidence to cycle.
// Do not allow a client to set these flags, level or reincarnations via RPC.
// Level stays ABSOLUTE and never resets on reincarnation.
struct CharacterProgression {
    std::uint16_t level = 1;
    std::uint8_t reincarnations = 0;
    std::uint8_t evidenceCycle = 0;
    std::uint8_t endgameMask = 0;
};

// All three content IDs MUST exist in the actual world/quest catalogue.
// No arbitrary IDs are invented or auto-approved here.
struct EndgameGateDefinition {
    std::uint8_t cycle = 0;
    std::uint32_t finalStoryQuestId = 0;
    std::uint32_t finalDungeonId = 0;
    std::uint32_t cycleBossId = 0;
    bool approved = false;
};
class EndgameGateCatalog final {
public:
    bool Register(EndgameGateDefinition definition);
    const EndgameGateDefinition* Find(std::uint8_t cycle) const;
private:
    std::unordered_map<std::uint8_t, EndgameGateDefinition> definitions_;
};

// This is a SERVER-ONLY event validated by the authoritative quest,
// instance or world-boss system before invoking PrepareEndgameCompletion.
// Never populate it directly from a client packet.
struct TrustedEndgameEvent {
    std::uint8_t cycle = 0;
    EndgameObjective objective = EndgameObjective::FinalStory;
    std::uint32_t contentId = 0;
};

enum class ProgressionError : std::uint8_t {
    None, InvalidState, Locked, RevisionConflict, RevisionExhausted,
    LevelCapReached, LevelCapNotReached, EndgameIncomplete,
    MaxReincarnationsReached, GateNotConfigured, EvidenceNotAccepted,
    EndgameLevelNotReached, AlreadyCompleted
};

struct ProgressionProposal {
    ProgressionError error = ProgressionError::InvalidState;
    inventory::State candidateInventory;
    CharacterProgression candidateCharacter;
    bool changed = false;
    bool Ok() const { return error == ProgressionError::None; }
};

class ProgressionDomain final {
public:
    static constexpr std::uint16_t LevelCap(std::uint8_t reincarnations) {
        return reincarnations <= MaxReincarnations
            ? static_cast<std::uint16_t>(
                (static_cast<unsigned>(reincarnations) + 1U) *
                LevelsPerReincarnation)
            : 0;
    }
    static constexpr std::uint8_t RequiredReincarnationsForLevel(
            std::uint32_t requiredLevel) {
        return requiredLevel >= 1 && requiredLevel <= MaxProgressionLevel
            ? static_cast<std::uint8_t>(
                (requiredLevel - 1U) / LevelsPerReincarnation)
            : static_cast<std::uint8_t>(MaxReincarnations + 1U);
    }
    static bool Validate(const CharacterProgression& character);
    static bool CanEquip(const CharacterProgression& character,
                         std::uint32_t requiredLevel);
    // Called only after an authenticated server XP/level calculation.
    // An over-cap level is never approved before rebirth.
    static ProgressionProposal PrepareLevelUp(
        const inventory::State& inventoryState,
        const inventory::Catalog& catalog,
        const CharacterProgression& character,
        std::uint64_t expectedRevision);
    // Called exclusively by verified world/quest/dungeon event handlers.
    // A gate can only be marked in the last 10 levels of its own cycle.
    static ProgressionProposal PrepareEndgameCompletion(
        const inventory::State& inventoryState,
        const inventory::Catalog& catalog,
        const EndgameGateCatalog& gates,
        const CharacterProgression& character,
        const TrustedEndgameEvent& trustedEvent,
        std::uint64_t expectedRevision);
    // At the 100-level cap, requires all 3 same-cycle achievements.
    // Both character and inventory revision must commit together.
    static ProgressionProposal PrepareReincarnation(
        const inventory::State& inventoryState,
        const inventory::Catalog& catalog,
        const EndgameGateCatalog& gates,
        const CharacterProgression& character,
        std::uint64_t expectedRevision);
};
} // namespace mistland::progression
