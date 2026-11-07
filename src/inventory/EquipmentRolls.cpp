#include "inventory/EquipmentRolls.h"
#include "inventory/ItemRewardPlanner.h" // Reuses the existing TrustedRandom contract.
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <unordered_set>
#include <utility>
#include <vector>

namespace mistland::inventory {
namespace {
constexpr std::size_t MaxRarityTiers = 16;

bool ValidRules(const EquipmentRollRules& rules, const Catalog& items,
                const EquipmentCatalog& equipment) {
    const Definition* item = items.Find(rules.definitionId);
    const EquipmentDefinition* spec = equipment.Find(rules.definitionId);
    if (!rules.approved || !item || item->kind != Kind::Equipment ||
        !spec || !spec->approved || rules.rarities.empty() ||
        rules.rarities.size() > MaxRarityTiers ||
        rules.affixes.size() > PrimaryEquipmentStats)
        return false;
    std::unordered_set<std::uint16_t> seenTiers;
    std::uint64_t totalTierWeight = 0;
    std::uint8_t maxAffixCount = 0;
    for (const auto& tier : rules.rarities) {
        // A roll cannot produce a rarity with no approved quality rule.
        // Tier 0 is the baseline (100% base stats).
        if (tier.weight == 0 || tier.rarity > spec->maxRarity ||
            (tier.rarity != 0 &&
             std::none_of(spec->qualityTiers.begin(), spec->qualityTiers.end(),
                          [&](const EquipmentQualityTier& q) {
                              return q.rarity == tier.rarity;
                          })) ||
            tier.affixCount > spec->maxAffixes ||
            tier.affixCount > MaxRandomEquipmentAffixes ||
            !seenTiers.insert(tier.rarity).second ||
            tier.weight > std::numeric_limits<std::uint64_t>::max() - totalTierWeight)
            return false;
        totalTierWeight += tier.weight;
        maxAffixCount = std::max(maxAffixCount, tier.affixCount);
    }
    if (maxAffixCount > rules.affixes.size()) return false;
    std::array<bool, PrimaryEquipmentStats> usedStats{};
    std::uint64_t totalAffixWeight = 0;
    for (const auto& range : rules.affixes) {
        const auto id = static_cast<std::uint32_t>(range.stat);
        if (id < 1 || id > PrimaryEquipmentStats) return false;
        const std::size_t index = static_cast<std::size_t>(id - 1);
        if (usedStats[index] || range.weight == 0 ||
            range.minValue <= 0 || range.maxValue < range.minValue ||
            range.maxValue > spec->affixCap[index] ||
            range.weight > std::numeric_limits<std::uint64_t>::max() - totalAffixWeight)
            return false;
        usedStats[index] = true;
        totalAffixWeight += range.weight;
    }
    return true;
}

EquipmentProposal Fail(EquipmentError e) {
    EquipmentProposal out;
    out.error = e;
    return out;
}

EquipmentError Check(const State& bag, const EquipmentState& worn,
                     const Catalog& items, const EquipmentCatalog& equipment,
                     std::uint64_t expectedRevision) {
    if (bag.revision != expectedRevision) return EquipmentError::RevisionConflict;
    if (bag.locked) return EquipmentError::Locked;
    if (bag.revision == std::numeric_limits<std::uint64_t>::max())
        return EquipmentError::RevisionExhausted;
    return EquipmentDomain::Validate(bag, worn, items, equipment);
}

EquipmentError ChooseIndex(const std::vector<std::uint64_t>& weights,
                           TrustedRandom& rng, std::size_t& selected) {
    std::uint64_t total = 0;
    for (std::uint64_t weight : weights) {
        if (weight > std::numeric_limits<std::uint64_t>::max() - total)
            return EquipmentError::InvalidAttributes;
        total += weight;
    }
    if (total == 0) return EquipmentError::InvalidAttributes;
    std::uint64_t offset = rng.NextBelow(total);
    if (offset >= total) return EquipmentError::InvalidAttributes;
    for (std::size_t i = 0; i < weights.size(); ++i) {
        if (offset < weights[i]) {
            selected = i;
            return EquipmentError::None;
        }
        offset -= weights[i];
    }
    return EquipmentError::InvalidAttributes;
}

EquipmentProposal Finish(State&& candidate, const EquipmentState& worn,
                         const Catalog& items, const EquipmentCatalog& equipment) {
    if (Domain::Validate(candidate, items) != Error::None)
        return Fail(EquipmentError::InvalidState);
    const EquipmentStatSummary stats = EquipmentDomain::Recalculate(
        candidate, worn, items, equipment);
    if (!stats.Ok()) return Fail(stats.error);
    EquipmentProposal result;
    result.error = EquipmentError::None;
    result.changed = true;
    result.candidateInventory = std::move(candidate);
    result.candidateEquipment = worn;
    result.derivedStats = stats;
    return result;
}
} // namespace

bool EquipmentRollCatalog::Register(EquipmentRollRules rules,
                                    const Catalog& items,
                                    const EquipmentCatalog& equipment) {
    if (!ValidRules(rules, items, equipment)) return false;
    return rules_.emplace(rules.definitionId, std::move(rules)).second;
}
const EquipmentRollRules* EquipmentRollCatalog::Find(
        std::uint32_t definitionId) const {
    auto it = rules_.find(definitionId);
    return it == rules_.end() ? nullptr : &it->second;
}

UnidentifiedEquipmentResult EquipmentRollDomain::MakeUnidentified(
        const Catalog& items, const EquipmentCatalog& equipment,
        const EquipmentRollCatalog& rules, std::uint32_t definitionId,
        bool bound, std::int64_t expiresAtUnix, std::int64_t nowUnix,
        ItemIdAllocator& idAllocator) {
    UnidentifiedEquipmentResult result;
    const Definition* generic = items.Find(definitionId);
    const EquipmentDefinition* spec = equipment.Find(definitionId);
    if (!generic || generic->kind != Kind::Equipment || !spec ||
        !spec->approved || !rules.Find(definitionId)) {
        result.error = EquipmentError::MissingDefinition;
        return result;
    }
    if (expiresAtUnix < 0 || nowUnix <= 0 ||
        (expiresAtUnix > 0 && expiresAtUnix <= nowUnix)) {
        result.error = EquipmentError::Expired;
        return result;
    }
    result.item.instanceId = idAllocator.NextInstanceId();
    const std::string& instanceId = result.item.instanceId;
    if (instanceId.size() != 32 ||
        instanceId == std::string(32, '0') ||
        !std::all_of(instanceId.begin(), instanceId.end(),
            [](unsigned char c) {
                return (c >= '0' && c <= '9') ||
                       (c >= 'a' && c <= 'f');
            })) {
        result.error = EquipmentError::InvalidItem;
        return result;
    }
    result.item.definitionId = definitionId;
    result.item.quantity = 1;
    result.item.bound = bound;
    result.item.expiresAtUnix = expiresAtUnix;
    result.item.equipment.emplace(); // No rarity/affixes before identification.
    result.error = EquipmentError::None;
    return result;
}

EquipmentProposal EquipmentRollDomain::IssueUnidentified(
        const State& bag, const EquipmentState& worn,
        const Catalog& items, const EquipmentCatalog& equipment,
        const EquipmentRollCatalog& rules, std::uint32_t definitionId,
        bool bound, std::int64_t expiresAtUnix, std::uint64_t expectedRevision,
        std::int64_t nowUnix, ItemIdAllocator& idAllocator) {
    const EquipmentError precheck = Check(bag, worn, items, equipment,
                                          expectedRevision);
    if (precheck != EquipmentError::None) return Fail(precheck);
    UnidentifiedEquipmentResult minted = MakeUnidentified(
        items, equipment, rules, definitionId, bound, expiresAtUnix,
        nowUnix, idAllocator);
    if (!minted.Ok()) return Fail(minted.error);
    Proposal issued = Domain::Grant(bag, items, minted.item,
                                    expectedRevision, nowUnix);
    if (!issued.Ok() || !issued.changed)
        return Fail(issued.error == Error::NoSpace ? EquipmentError::NoSpace
                                                  : EquipmentError::InvalidItem);
    // Validate both storage and equipped IDs. Domain::Grant alone does not
    // see the worn array, but Finish/EquipmentDomain::Recalculate does.
    return Finish(std::move(issued.candidate), worn, items, equipment);
}

EquipmentProposal EquipmentRollDomain::Identify(
        const State& bag, const EquipmentState& worn,
        const Catalog& items, const EquipmentCatalog& equipment,
        const EquipmentRollCatalog& rules, std::size_t bagSlot,
        const std::string& expectedInstanceId, std::uint64_t expectedRevision,
        std::int64_t nowUnix, TrustedRandom& random) {
    const EquipmentError precheck = Check(bag, worn, items, equipment,
                                          expectedRevision);
    if (precheck != EquipmentError::None) return Fail(precheck);
    if (bagSlot >= bag.unlockedBagSlots) return Fail(EquipmentError::InvalidSlot);
    const auto& entry = bag.bag[bagSlot];
    if (!entry) return Fail(EquipmentError::EmptySlot);
    if (entry->instanceId != expectedInstanceId)
        return Fail(EquipmentError::SnapshotMismatch);
    if (nowUnix <= 0 || (entry->expiresAtUnix > 0 &&
                        entry->expiresAtUnix <= nowUnix))
        return Fail(EquipmentError::Expired);
    const EquipmentDefinition* spec = equipment.Find(entry->definitionId);
    const EquipmentRollRules* profile = rules.Find(entry->definitionId);
    if (!spec || !profile) return Fail(EquipmentError::MissingDefinition);
    if (!entry->equipment || entry->quantity != 1)
        return Fail(EquipmentError::InvalidItem);
    if (entry->equipment->identified) return Fail(EquipmentError::AlreadyIdentified);
    // A dropped mystery item has no hidden rolls to leak or regenerate.
    if (entry->equipment->rarity != 0 ||
        entry->equipment->upgradeLevel != 0 ||
        !entry->equipment->affixes.empty())
        return Fail(EquipmentError::InvalidAttributes);
    std::vector<std::uint64_t> weights;
    weights.reserve(profile->rarities.size());
    for (const auto& tier : profile->rarities) weights.push_back(tier.weight);
    std::size_t rarityIndex = 0;
    if (ChooseIndex(weights, random, rarityIndex) != EquipmentError::None)
        return Fail(EquipmentError::InvalidAttributes);
    const RarityRoll& tier = profile->rarities[rarityIndex];
    State candidate = bag;
    auto& data = *candidate.bag[bagSlot]->equipment;
    data.rarity = tier.rarity;
    data.identified = true;
    // Affix types are weighted, but never repeated within one equipment.
    std::vector<std::size_t> available;
    available.reserve(profile->affixes.size());
    for (std::size_t i = 0; i < profile->affixes.size(); ++i)
        available.push_back(i);
    for (std::uint8_t draw = 0; draw < tier.affixCount; ++draw) {
        weights.clear();
        for (const std::size_t index : available)
            weights.push_back(profile->affixes[index].weight);
        std::size_t selected = 0;
        if (ChooseIndex(weights, random, selected) != EquipmentError::None)
            return Fail(EquipmentError::InvalidAttributes);
        const auto& choice = profile->affixes[available[selected]];
        const std::uint64_t count =
            static_cast<std::uint64_t>(choice.maxValue - choice.minValue) + 1;
        const std::uint64_t offset = random.NextBelow(count);
        if (offset >= count) return Fail(EquipmentError::InvalidAttributes);
        const auto value = static_cast<std::int32_t>(
            static_cast<std::int64_t>(choice.minValue) +
            static_cast<std::int64_t>(offset));
        data.affixes.push_back({static_cast<std::uint32_t>(choice.stat), value});
        available.erase(available.begin() +
                        static_cast<std::ptrdiff_t>(selected));
    }
    ++candidate.revision;
    return Finish(std::move(candidate), worn, items, equipment);
}
} // namespace mistland::inventory
