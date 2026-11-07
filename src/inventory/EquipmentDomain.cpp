#include "inventory/EquipmentDomain.h"

#include <algorithm>
#include <limits>
#include <string>
#include <unordered_set>
#include <unordered_map>
#include <utility>

namespace mistland::inventory {
namespace {

constexpr std::int64_t MaxApprovedStatPerPiece = 1000000000LL;
constexpr std::uint32_t BaseMultiplierBps = 10000;
// Defensive limit only; actual percentages must be individually approved.
constexpr std::uint32_t MaxConfiguredMultiplierBps = 30000;

bool SlotValid(EquipmentSlot slot) {
    return static_cast<unsigned>(slot) < MainEquipmentSlots;
}

bool ValidHexId(const std::string& id) {
    if (id.size() != 32 || id == std::string(32, '0')) return false;
    return std::all_of(id.begin(), id.end(), [](unsigned char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
    });
}

bool Expired(const Item& item, std::int64_t now) {
    return item.expiresAtUnix > 0 && item.expiresAtUnix <= now;
}

bool DefinitionValid(const EquipmentDefinition& spec,
                     const Catalog& items) {
    const Definition* generic = items.Find(spec.definitionId);
    if (!spec.approved || !generic ||
        generic->kind != Kind::Equipment || generic->maxStack != 1 ||
        !SlotValid(spec.slot) || spec.legacyType < 100 ||
        spec.legacyType > 110 ||
        static_cast<unsigned>(spec.legacyType - 100) !=
            static_cast<unsigned>(spec.slot) ||
        spec.requiredLevel == 0 ||
        spec.requiredLevel > MaxBalancedEquipmentLevel ||
        spec.maxAffixes > MaxRandomEquipmentAffixes)
        return false;
    const FlatStats budget =
        EquipmentBudgetForLevel(spec.requiredLevel);
    std::uint64_t combinedBudgetBps = 0;
    for (std::size_t i = 0; i < PrimaryEquipmentStats; ++i) {
        if (spec.baseFlat[i] < 0 ||
            spec.baseFlat[i] > MaxApprovedStatPerPiece ||
            spec.baseFlat[i] > budget[i] ||
            spec.affixCap[i] < 0 ||
            spec.affixCap[i] > MaxApprovedStatPerPiece ||
            spec.affixCap[i] >
                std::max<std::int64_t>(1, budget[i] / 6))
            return false;
        combinedBudgetBps += static_cast<std::uint64_t>(
            spec.baseFlat[i] * EquipmentStatBasisPoints / budget[i]);
    }
    if (combinedBudgetBps > MaxCombinedEquipmentBudgetBps)
        return false;
    std::unordered_set<std::uint16_t> seenQualities;
    if (spec.qualityTiers.size() > spec.maxRarity) return false;
    for (const EquipmentQualityTier& tier : spec.qualityTiers) {
        if (tier.rarity == 0 || tier.rarity > spec.maxRarity ||
            tier.baseMultiplierBps < BaseMultiplierBps ||
            tier.baseMultiplierBps > MaxConfiguredMultiplierBps ||
            !seenQualities.insert(tier.rarity).second)
            return false;
    }
    // Old items with no approved upgrade policy may remain at +0 only.
    if (spec.pieceUpgradeTiers.size() > spec.maxUpgradeLevel ||
        spec.pieceUpgradeTiers.size() > 100)
        return false;
    std::uint32_t lastBonusBps = 0;
    for (std::size_t i = 0; i < spec.pieceUpgradeTiers.size(); ++i) {
        const auto& tier = spec.pieceUpgradeTiers[i];
        const Definition* material = items.Find(tier.materialDefinitionId);
        if (tier.level != i + 1 || tier.baseBonusBps <= lastBonusBps ||
            tier.baseBonusBps > 4000 || !material ||
            material->kind != Kind::Material ||
            tier.materialQuantity == 0 || tier.boundCoinCost == 0)
            return false;
        lastBonusBps = tier.baseBonusBps;
    }
    return true;
}

EquipmentError CheckWornItem(const Item& item, EquipmentSlot slot,
                             const Catalog& items,
                             const EquipmentCatalog& definitions) {
    const Definition* generic = items.Find(item.definitionId);
    const EquipmentDefinition* spec = definitions.Find(item.definitionId);
    if (!generic || generic->kind != Kind::Equipment || !spec ||
        !DefinitionValid(*spec, items))
        return EquipmentError::MissingDefinition;
    if (spec->slot != slot) return EquipmentError::InvalidSlot;
    if (!ValidHexId(item.instanceId) || item.quantity != 1 ||
        item.expiresAtUnix < 0 || !item.equipment)
        return EquipmentError::InvalidItem;
    const EquipmentData& eq = *item.equipment;
    // No unidentified piece may be worn, even if a corrupt SQL row or a
    // future caller attempts to bypass PutOn.
    if (!eq.identified) return EquipmentError::NotIdentified;
    if (eq.rarity > spec->maxRarity ||
        eq.upgradeLevel > spec->maxUpgradeLevel ||
        eq.upgradeLevel > spec->pieceUpgradeTiers.size() ||
        eq.affixes.size() > spec->maxAffixes)
        return EquipmentError::InvalidAttributes;
    if (eq.rarity != 0 &&
        std::none_of(spec->qualityTiers.begin(), spec->qualityTiers.end(),
                     [&](const EquipmentQualityTier& tier) {
                         return tier.rarity == eq.rarity;
                     }))
        return EquipmentError::MissingDefinition;
    std::array<bool, PrimaryEquipmentStats> seen{};
    for (const AffixRoll& affix : eq.affixes) {
        if (affix.typeId == 0 ||
            affix.typeId > PrimaryEquipmentStats)
            return EquipmentError::InvalidAttributes;
        const std::size_t index = affix.typeId - 1;
        if (seen[index] || affix.value <= 0 ||
            affix.value > spec->affixCap[index])
            return EquipmentError::InvalidAttributes;
        seen[index] = true;
    }
    return EquipmentError::None;
}

EquipmentStatSummary SumStats(const EquipmentState& equipment,
                              const Catalog& items,
                              const EquipmentCatalog& definitions) {

    EquipmentStatSummary out;
    out.error = EquipmentError::None;
    std::unordered_map<std::uint32_t, std::size_t> setCounts;
    for (std::size_t slot = 0; slot < MainEquipmentSlots; ++slot) {
        if (!equipment.worn[slot]) continue;
        const Item& item = *equipment.worn[slot];
        EquipmentError error = CheckWornItem(
            item, static_cast<EquipmentSlot>(slot), items, definitions);
        if (error != EquipmentError::None) {
            out.error = error;
            return out;
        }
        const EquipmentDefinition* spec =
            definitions.Find(item.definitionId);
        std::uint32_t multiplierBps = BaseMultiplierBps;
        if (item.equipment->rarity != 0) {
            const auto tier = std::find_if(
                spec->qualityTiers.begin(), spec->qualityTiers.end(),
                [&](const EquipmentQualityTier& t) {
                    return t.rarity == item.equipment->rarity;
                });
            if (tier == spec->qualityTiers.end()) {
                out.error = EquipmentError::MissingDefinition;
                return out;
            }
            multiplierBps = tier->baseMultiplierBps;
        }
        // Matches legacy Equipment::GetAttr(): quality adjusts base stats
        // only; random affixes, slot strengthening and sets are added later.
        // baseFlat <= 1e9 and multiplier <= 30000, so multiply fits int64.
        for (std::size_t stat = 0; stat < PrimaryEquipmentStats; ++stat) {
            const std::int64_t scaledBase =
                spec->baseFlat[stat] *
                static_cast<std::int64_t>(multiplierBps) /
                static_cast<std::int64_t>(BaseMultiplierBps);
            if (out.total[stat] >
                std::numeric_limits<std::int64_t>::max() - scaledBase) {
                out.error = EquipmentError::StatOverflow;
                return out;
            }
            out.total[stat] += scaledBase;
        }
        // Piece upgrades add to the base percentage, not to the quality
        // result. This avoids compounding rarity x upgrade x set power.
        if (item.equipment->upgradeLevel > 0) {
            const auto level = item.equipment->upgradeLevel;
            if (level > spec->pieceUpgradeTiers.size()) {
                out.error = EquipmentError::InvalidAttributes;
                return out;
            }
            const std::uint32_t bonusBps =
                spec->pieceUpgradeTiers[level - 1].baseBonusBps;
            for (std::size_t stat = 0; stat < PrimaryEquipmentStats; ++stat) {
                const std::int64_t bonus = spec->baseFlat[stat] *
                    static_cast<std::int64_t>(bonusBps) /
                    static_cast<std::int64_t>(BaseMultiplierBps);
                if (out.total[stat] >
                    std::numeric_limits<std::int64_t>::max() - bonus) {
                    out.error = EquipmentError::StatOverflow;
                    return out;
                }
                out.total[stat] += bonus;
            }
        }
        if (item.equipment->identified) {
            for (const AffixRoll& affix : item.equipment->affixes) {
                const std::size_t index = affix.typeId - 1;
                if (out.total[index] >
                    std::numeric_limits<std::int64_t>::max() -
                        affix.value) {
                    out.error = EquipmentError::StatOverflow;
                    return out;
                }
                out.total[index] += affix.value;
            }
        }
        const std::uint16_t strengthenLevel = equipment.slotStrengthen[slot];
        if (strengthenLevel > 0) {
            const auto* policy = definitions.FindStrengthen(
                static_cast<EquipmentSlot>(slot));
            if (!policy || strengthenLevel > policy->tiers.size()) {
                out.error = EquipmentError::InvalidAttributes;
                return out;
            }
            const FlatStats& bonus = policy->tiers[strengthenLevel - 1].bonus;
            for (std::size_t stat = 0; stat < PrimaryEquipmentStats; ++stat) {
                if (out.total[stat] >
                    std::numeric_limits<std::int64_t>::max() - bonus[stat]) {
                    out.error = EquipmentError::StatOverflow;
                    return out;
                }
                out.total[stat] += bonus[stat];
            }
        }
        if (spec->setId != 0) {
            if (!definitions.FindSet(spec->setId)) {
                out.error = EquipmentError::MissingDefinition;
                return out;
            }
            ++setCounts[spec->setId];
        }
        ++out.equippedCount;
    }
    // Each approved set tier represents the TOTAL bonus at that piece count:
    // only the highest reached tier applies, never accidental double-credit.
    for (const auto& count : setCounts) {
        const auto* set = definitions.FindSet(count.first);
        if (!set) {
            out.error = EquipmentError::MissingDefinition;
            return out;
        }
        const EquipmentSetTier* highest = nullptr;
        for (const auto& tier : set->tiers)
            if (tier.pieces <= count.second) highest = &tier;
        if (!highest) continue;
        for (std::size_t stat = 0; stat < PrimaryEquipmentStats; ++stat) {
            if (out.total[stat] >
                std::numeric_limits<std::int64_t>::max() - highest->bonus[stat]) {
                out.error = EquipmentError::StatOverflow;
                return out;
            }
            out.total[stat] += highest->bonus[stat];
        }
    }
    return out;
}

EquipmentProposal Rejected(EquipmentError error) {
    EquipmentProposal out;
    out.error = error;
    return out;
}

EquipmentError Precheck(const State& inventory,
                         const EquipmentState& equipment,
                         const Catalog& items,
                         const EquipmentCatalog& definitions,
                         std::uint64_t expectedRevision) {
    if (inventory.revision != expectedRevision)
        return EquipmentError::RevisionConflict;
    if (inventory.locked) return EquipmentError::Locked;
    if (expectedRevision == std::numeric_limits<std::uint64_t>::max())
        return EquipmentError::RevisionExhausted;
    return EquipmentDomain::Validate(inventory, equipment, items,
                                     definitions);
}

EquipmentProposal Completed(State&& bag, EquipmentState&& worn,
                            const Catalog& items,
                            const EquipmentCatalog& definitions) {
    EquipmentStatSummary summary = SumStats(worn, items, definitions);
    if (!summary.Ok()) return Rejected(summary.error);
    ++bag.revision;
    EquipmentProposal out;
    out.error = EquipmentError::None;
    out.changed = true;
    out.candidateInventory = std::move(bag);
    out.candidateEquipment = std::move(worn);
    out.derivedStats = std::move(summary);
    return out;
}
} // namespace

bool EquipmentCatalog::Register(EquipmentDefinition definition,
                                const Catalog& items) {
    if (!DefinitionValid(definition, items)) return false;
    return definitions_.emplace(definition.definitionId,
                                std::move(definition)).second;
}

const EquipmentDefinition* EquipmentCatalog::Find(
        std::uint32_t definitionId) const {
    auto it = definitions_.find(definitionId);
    return it == definitions_.end() ? nullptr : &it->second;
}

EquipmentError EquipmentDomain::ValidateLooseItem(
        const Item& item, const Catalog& items,
        const EquipmentCatalog& definitions) {
    const Definition* generic = items.Find(item.definitionId);
    const EquipmentDefinition* spec = definitions.Find(item.definitionId);
    if (!generic || generic->kind != Kind::Equipment ||
        !spec || !DefinitionValid(*spec, items))
        return EquipmentError::MissingDefinition;
    if (!item.equipment || item.quantity != 1 ||
        item.expiresAtUnix < 0 || !ValidHexId(item.instanceId))
        return EquipmentError::InvalidItem;
    if (!item.equipment->identified) {
        // Domain::Validate checks this too; repeat it here so isolated
        // callers cannot launder unidentified pieces with hidden rolls.
        if (item.equipment->rarity != 0 ||
            item.equipment->upgradeLevel != 0 ||
            !item.equipment->affixes.empty())
            return EquipmentError::InvalidAttributes;
        return EquipmentError::None;
    }
    return CheckWornItem(item, spec->slot, items, definitions);
}

EquipmentError EquipmentDomain::Validate(
        const State& inventory, const EquipmentState& equipment,
        const Catalog& items, const EquipmentCatalog& definitions) {
    if (Domain::Validate(inventory, items) != Error::None)
        return EquipmentError::InvalidState;

    for (std::size_t index = 0; index < MainEquipmentSlots; ++index) {
        const auto level = equipment.slotStrengthen[index];
        if (level == 0) continue;
        const auto* rule = definitions.FindStrengthen(
            static_cast<EquipmentSlot>(index));
        if (!rule || level > rule->tiers.size())
            return EquipmentError::InvalidAttributes;
    }
    std::unordered_set<std::string> seen;
    for (const auto* slots : {&inventory.bag, &inventory.storage}) {
        for (const auto& entry : *slots) {
            if (!entry) continue;
            const Definition* def = items.Find(entry->definitionId);
            if (!def) return EquipmentError::MissingDefinition;
            if (def->kind == Kind::Equipment) {
                const EquipmentError validated = ValidateLooseItem(
                    *entry, items, definitions);
                if (validated != EquipmentError::None) return validated;
            }
            if (!seen.insert(entry->instanceId).second)
                return EquipmentError::DuplicateInstance;
        }
    }
    for (std::size_t index = 0; index < MainEquipmentSlots; ++index) {
        const auto& entry = equipment.worn[index];
        if (!entry) continue;
        EquipmentError error = CheckWornItem(
            *entry, static_cast<EquipmentSlot>(index), items, definitions);
        if (error != EquipmentError::None) return error;
        if (!seen.insert(entry->instanceId).second)
            return EquipmentError::DuplicateInstance;
    }
    return SumStats(equipment, items, definitions).error;
}

EquipmentStatSummary EquipmentDomain::Recalculate(
        const State& inventory, const EquipmentState& equipment,
        const Catalog& items, const EquipmentCatalog& definitions) {
    EquipmentStatSummary summary;
    const EquipmentError valid = Validate(inventory, equipment,
                                          items, definitions);
    if (valid != EquipmentError::None) {
        summary.error = valid;
        return summary;
    }
    return SumStats(equipment, items, definitions);
}

EquipmentProposal EquipmentDomain::PutOn(
        const State& inventory, const EquipmentState& equipment,
        const Catalog& items, const EquipmentCatalog& definitions,
        std::size_t bagSlot, const std::string& expectedInstanceId,
        std::uint64_t expectedRevision,
        const progression::CharacterProgression& trustedProgression,
        std::int64_t nowUnix) {
    const EquipmentError checked = Precheck(
        inventory, equipment, items, definitions, expectedRevision);
    if (checked != EquipmentError::None) return Rejected(checked);
    if (bagSlot >= inventory.unlockedBagSlots)
        return Rejected(EquipmentError::InvalidSlot);
    const auto& source = inventory.bag[bagSlot];
    if (!source) return Rejected(EquipmentError::EmptySlot);
    if (source->instanceId != expectedInstanceId)
        return Rejected(EquipmentError::SnapshotMismatch);
    if (Expired(*source, nowUnix)) return Rejected(EquipmentError::Expired);
    const EquipmentDefinition* spec =
        definitions.Find(source->definitionId);
    if (!spec) return Rejected(EquipmentError::MissingDefinition);
    EquipmentError validItem = CheckWornItem(
        *source, spec->slot, items, definitions);
    if (validItem != EquipmentError::None) return Rejected(validItem);
    if (!source->equipment->identified)
        return Rejected(EquipmentError::NotIdentified);
    if (!progression::ProgressionDomain::Validate(trustedProgression))
        return Rejected(EquipmentError::InvalidState);
    if (progression::ProgressionDomain::RequiredReincarnationsForLevel(
            spec->requiredLevel) > trustedProgression.reincarnations)
        return Rejected(EquipmentError::ReincarnationRequired);
    if (trustedProgression.level < spec->requiredLevel)
        return Rejected(EquipmentError::LevelRestricted);

    State bag = inventory;
    EquipmentState worn = equipment;
    // An occupied slot is returned to the exact bag slot just vacated.
    // It works even when the bag is otherwise full, preserving both IDs.
    std::swap(bag.bag[bagSlot],
              worn.worn[static_cast<std::size_t>(spec->slot)]);
    return Completed(std::move(bag), std::move(worn), items, definitions);
}

EquipmentProposal EquipmentDomain::TakeOff(
        const State& inventory, const EquipmentState& equipment,
        const Catalog& items, const EquipmentCatalog& definitions,
        EquipmentSlot slot, const std::string& expectedInstanceId,
        std::uint64_t expectedRevision,
        std::optional<std::size_t> targetBagSlot) {
    const EquipmentError checked = Precheck(
        inventory, equipment, items, definitions, expectedRevision);
    if (checked != EquipmentError::None) return Rejected(checked);
    if (!SlotValid(slot)) return Rejected(EquipmentError::InvalidSlot);
    const auto& equipped =
        equipment.worn[static_cast<std::size_t>(slot)];
    if (!equipped) return Rejected(EquipmentError::EmptySlot);
    if (equipped->instanceId != expectedInstanceId)
        return Rejected(EquipmentError::SnapshotMismatch);

    std::size_t destination = inventory.unlockedBagSlots;
    if (targetBagSlot) {
        if (*targetBagSlot >= inventory.unlockedBagSlots)
            return Rejected(EquipmentError::InvalidSlot);
        destination = *targetBagSlot;
        if (inventory.bag[destination])
            return Rejected(EquipmentError::NoSpace);
    } else {
        for (std::size_t i = 0; i < inventory.unlockedBagSlots; ++i) {
            if (!inventory.bag[i]) {
                destination = i;
                break;
            }
        }
        if (destination == inventory.unlockedBagSlots)
            return Rejected(EquipmentError::NoSpace);
    }
    State bag = inventory;
    EquipmentState worn = equipment;
    std::swap(bag.bag[destination],
              worn.worn[static_cast<std::size_t>(slot)]);
    return Completed(std::move(bag), std::move(worn), items, definitions);
}
} // namespace mistland::inventory
