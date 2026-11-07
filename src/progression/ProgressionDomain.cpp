#include "progression/ProgressionDomain.h"
#include <limits>
#include <utility>

namespace mistland::progression {
namespace {
using inventory::Catalog;
using inventory::State;

ProgressionProposal Reject(ProgressionError error) {
    ProgressionProposal result;
    result.error = error;
    return result;
}
ProgressionError Precheck(const State& bag, const Catalog& catalog,
                          const CharacterProgression& character,
                          std::uint64_t revision) {
    if (bag.revision != revision) return ProgressionError::RevisionConflict;
    if (bag.locked) return ProgressionError::Locked;
    if (revision == std::numeric_limits<std::uint64_t>::max())
        return ProgressionError::RevisionExhausted;
    if (!ProgressionDomain::Validate(character) ||
        inventory::Domain::Validate(bag, catalog) != inventory::Error::None)
        return ProgressionError::InvalidState;
    return ProgressionError::None;
}
ProgressionProposal Complete(const State& bag,
                              CharacterProgression progressed) {
    ProgressionProposal result;
    result.error = ProgressionError::None;
    result.changed = true;
    result.candidateInventory = bag;
    ++result.candidateInventory.revision;
    result.candidateCharacter = std::move(progressed);
    return result;
}
} // namespace

bool EndgameGateCatalog::Register(EndgameGateDefinition definition) {
    if (!definition.approved ||
        definition.cycle >= MaxReincarnations ||
        definition.finalStoryQuestId == 0 ||
        definition.finalDungeonId == 0 ||
        definition.cycleBossId == 0)
        return false;
    return definitions_.emplace(definition.cycle, definition).second;
}
const EndgameGateDefinition* EndgameGateCatalog::Find(
        std::uint8_t cycle) const {
    const auto it = definitions_.find(cycle);
    return it == definitions_.end() ? nullptr : &it->second;
}

bool ProgressionDomain::Validate(const CharacterProgression& character) {
    if (character.reincarnations > MaxReincarnations ||
        character.evidenceCycle != character.reincarnations ||
        character.level < 1 || character.level > LevelCap(character.reincarnations) ||
        (character.endgameMask &
         static_cast<std::uint8_t>(~RequiredEndgameMask)) != 0)
        return false;
    const std::uint16_t previousCycleEnd = static_cast<std::uint16_t>(
        character.reincarnations * LevelsPerReincarnation);
    return character.level >= (previousCycleEnd == 0 ? 1 : previousCycleEnd);
}
bool ProgressionDomain::CanEquip(const CharacterProgression& character,
                                 std::uint32_t requiredLevel) {
    return Validate(character) && requiredLevel >= 1 &&
           requiredLevel <= character.level &&
           RequiredReincarnationsForLevel(requiredLevel) <=
               character.reincarnations;
}
ProgressionProposal ProgressionDomain::PrepareLevelUp(
        const State& bag, const Catalog& catalog,
        const CharacterProgression& character,
        std::uint64_t expectedRevision) {
    const auto status = Precheck(bag, catalog, character, expectedRevision);
    if (status != ProgressionError::None) return Reject(status);
    if (character.level >= LevelCap(character.reincarnations))
        return Reject(ProgressionError::LevelCapReached);
    CharacterProgression next = character;
    ++next.level;
    return Complete(bag, next);
}
ProgressionProposal ProgressionDomain::PrepareEndgameCompletion(
        const State& bag, const Catalog& catalog,
        const EndgameGateCatalog& gates,
        const CharacterProgression& character,
        const TrustedEndgameEvent& event,
        std::uint64_t expectedRevision) {
    const auto status = Precheck(bag, catalog, character, expectedRevision);
    if (status != ProgressionError::None) return Reject(status);
    const EndgameGateDefinition* gate = gates.Find(character.reincarnations);
    if (!gate) return Reject(ProgressionError::GateNotConfigured);
    if (character.level <
        LevelCap(character.reincarnations) - 9U)
        return Reject(ProgressionError::EndgameLevelNotReached);
    if (event.cycle != character.reincarnations || event.contentId == 0)
        return Reject(ProgressionError::EvidenceNotAccepted);
    std::uint32_t requiredContentId = 0;
    switch (event.objective) {
        case EndgameObjective::FinalStory:
            requiredContentId = gate->finalStoryQuestId;
            break;
        case EndgameObjective::FinalDungeon:
            requiredContentId = gate->finalDungeonId;
            break;
        case EndgameObjective::CycleBoss:
            requiredContentId = gate->cycleBossId;
            break;
        default:
            return Reject(ProgressionError::EvidenceNotAccepted);
    }
    if (event.contentId != requiredContentId)
        return Reject(ProgressionError::EvidenceNotAccepted);
    const std::uint8_t bit = static_cast<std::uint8_t>(event.objective);
    if ((character.endgameMask & bit) != 0)
        return Reject(ProgressionError::AlreadyCompleted);
    CharacterProgression next = character;
    next.endgameMask |= bit;
    return Complete(bag, next);
}

ProgressionProposal ProgressionDomain::PrepareReincarnation(
        const State& bag, const Catalog& catalog,
        const EndgameGateCatalog& gates,
        const CharacterProgression& character,
        std::uint64_t expectedRevision) {
    const auto status = Precheck(bag, catalog, character, expectedRevision);
    if (status != ProgressionError::None) return Reject(status);
    if (character.reincarnations >= MaxReincarnations)
        return Reject(ProgressionError::MaxReincarnationsReached);
    if (!gates.Find(character.reincarnations))
        return Reject(ProgressionError::GateNotConfigured);
    if (character.level != LevelCap(character.reincarnations))
        return Reject(ProgressionError::LevelCapNotReached);
    if ((character.endgameMask & RequiredEndgameMask) !=
        RequiredEndgameMask)
        return Reject(ProgressionError::EndgameIncomplete);
    CharacterProgression next = character;
    ++next.reincarnations;
    // The next cycle requires NEW boss, dungeon and story evidence.
    next.evidenceCycle = next.reincarnations;
    next.endgameMask = 0;
    // Global level stays 100, 200, ... after rebirth; no equipment reset.
    return Complete(bag, next);
}
} // namespace mistland::progression
