#include "inventory/EquipmentAdvancement.h"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <unordered_set>
#include <utility>

namespace mistland::inventory {
namespace {
constexpr std::int64_t MaxConfiguredBonus = 1000000000LL;
constexpr std::size_t MaxStrengthenTiers = 100;
constexpr std::size_t MaxSetTiers = MainEquipmentSlots;

bool ValidBonus(const FlatStats& values) {
    return std::all_of(values.begin(), values.end(), [](std::int64_t value) {
        return value >= 0 && value <= MaxConfiguredBonus;
    });
}
EquipmentError Check(const State& bag, const EquipmentState& equipped,
                     const Catalog& items, const EquipmentCatalog& catalog,
                     std::uint64_t revision) {
    if (bag.revision != revision) return EquipmentError::RevisionConflict;
    if (bag.locked) return EquipmentError::Locked;
    if (revision == std::numeric_limits<std::uint64_t>::max())
        return EquipmentError::RevisionExhausted;
    return EquipmentDomain::Validate(bag, equipped, items, catalog);
}
EquipmentProposal Complete(State&& bag, EquipmentState&& equipped,
                           const Catalog& items,
                           const EquipmentCatalog& catalog) {
    EquipmentProposal plan;
    plan.derivedStats = EquipmentDomain::Recalculate(bag, equipped, items, catalog);
    if (!plan.derivedStats.Ok()) {
        plan.error = plan.derivedStats.error;
        return plan;
    }
    plan.error = EquipmentError::None;
    plan.changed = true;
    plan.candidateInventory = std::move(bag);
    plan.candidateEquipment = std::move(equipped);
    return plan;
}
StrengthenPlan FailStrengthen(EquipmentError reason) {
    StrengthenPlan result;
    result.error = reason;
    return result;
}
SalvagePlan FailSalvage(EquipmentError reason) {
    SalvagePlan result;
    result.error = reason;
    return result;
}
}

bool EquipmentCatalog::RegisterStrengthen(SlotStrengthenRules rules,
                                          const Catalog& items) {
    const auto index = static_cast<std::uint8_t>(rules.slot);
    if (!rules.approved || index >= MainEquipmentSlots ||
        rules.referenceLevel == 0 ||
        rules.referenceLevel > MaxBalancedEquipmentLevel ||
        rules.tiers.empty() || rules.tiers.size() > MaxStrengthenTiers)
        return false;
    const FlatStats budget =
        EquipmentBudgetForLevel(rules.referenceLevel);
    for (std::size_t i = 0; i < rules.tiers.size(); ++i) {
        const StrengthenTier& tier = rules.tiers[i];
        if (tier.level != i + 1 || !ValidBonus(tier.bonus)) return false;
        unsigned nonzeroStats = 0;
        for (std::size_t stat = 0; stat < PrimaryEquipmentStats; ++stat) {
            if (tier.bonus[stat] > 0) ++nonzeroStats;
            if (tier.bonus[stat] >
                budget[stat] * 2000 / EquipmentStatBasisPoints)
                return false;
        }
        // Each slot upgrades a chosen attribute, not every combat stat.
        if (nonzeroStats > 1) return false;
        const bool hasMaterial = tier.materialDefinitionId != 0;
        if ((tier.materialQuantity != 0) != hasMaterial ||
            (!hasMaterial && tier.boundCoinCost == 0)) return false;
        if (hasMaterial) {
            const Definition* def = items.Find(tier.materialDefinitionId);
            if (!def || def->kind != Kind::Material) return false;
        }
    }
    return strengthen_.emplace(index, std::move(rules)).second;
}
const SlotStrengthenRules* EquipmentCatalog::FindStrengthen(
        EquipmentSlot slot) const {
    const auto it = strengthen_.find(static_cast<std::uint8_t>(slot));
    return it == strengthen_.end() ? nullptr : &it->second;
}
bool EquipmentCatalog::RegisterSet(EquipmentSetRules rules) {
    if (!rules.approved || rules.setId == 0 ||
        rules.referenceLevel == 0 ||
        rules.referenceLevel > MaxBalancedEquipmentLevel ||
        rules.tiers.empty() || rules.tiers.size() > MaxSetTiers)
        return false;
    const FlatStats budget =
        EquipmentBudgetForLevel(rules.referenceLevel);
    std::uint8_t last = 0;
    for (const EquipmentSetTier& tier : rules.tiers) {
        if (tier.pieces <= last || tier.pieces > MainEquipmentSlots ||
            !ValidBonus(tier.bonus)) return false;
        for (std::size_t stat = 0; stat < PrimaryEquipmentStats; ++stat)
            if (tier.bonus[stat] >
                budget[stat] * 1000 / EquipmentStatBasisPoints)
                return false;
        last = tier.pieces;
    }
    return sets_.emplace(rules.setId, std::move(rules)).second;
}
const EquipmentSetRules* EquipmentCatalog::FindSet(std::uint32_t id) const {
    const auto it = sets_.find(id);
    return it == sets_.end() ? nullptr : &it->second;
}

bool EquipmentSalvageCatalog::Register(SalvageRules rule,
                                       const Catalog& items,
                                       const EquipmentCatalog& equipment) {
    const auto* def = items.Find(rule.equipmentDefinitionId);
    const auto* spec = equipment.Find(rule.equipmentDefinitionId);
    if (!rule.approved || !def || def->kind != Kind::Equipment ||
        !def->canRecycle || def->recycleType != rule.legacyRecycleType ||
        (rule.legacyRecycleType != 9 && rule.legacyRecycleType != 10) ||
        !spec || rule.tiers.empty() || rule.tiers.size() > 16)
        return false;
    std::unordered_set<std::uint16_t> seen;
    for (const auto& tier : rule.tiers) {
        const auto* result = items.Find(tier.outputDefinitionId);
        if (tier.rarity > spec->maxRarity || !seen.insert(tier.rarity).second ||
            !result || result->kind != Kind::Material ||
            tier.quantity == 0 || tier.quantity > MaxContainerSlots)
            return false;
    }
    return rules_.emplace(rule.equipmentDefinitionId, std::move(rule)).second;
}
const SalvageRules* EquipmentSalvageCatalog::Find(std::uint32_t id) const {
    const auto it = rules_.find(id);
    return it == rules_.end() ? nullptr : &it->second;
}

StrengthenPlan EquipmentAdvancement::PreparePieceUpgrade(
        const State& inventory, const EquipmentState& equipped,
        const Catalog& items, const EquipmentCatalog& equipment,
        PieceUpgradeTarget target, const std::string& expectedInstanceId,
        std::uint64_t expectedRevision, std::int64_t nowUnix,
        std::uint64_t trustedBoundCoinBalance) {
    const EquipmentError status = Check(
        inventory, equipped, items, equipment, expectedRevision);
    if (status != EquipmentError::None) return FailStrengthen(status);
    if (nowUnix <= 0) return FailStrengthen(EquipmentError::InvalidState);
    if (target.place != PieceLocation::Bag &&
        target.place != PieceLocation::Worn)
        return FailStrengthen(EquipmentError::InvalidSlot);
    if ((target.place == PieceLocation::Bag &&
         target.index >= inventory.unlockedBagSlots) ||
        (target.place == PieceLocation::Worn &&
         target.index >= MainEquipmentSlots))
        return FailStrengthen(EquipmentError::InvalidSlot);

    const std::optional<Item>& selected = target.place == PieceLocation::Bag
        ? inventory.bag[target.index]
        : equipped.worn[target.index];
    if (!selected) return FailStrengthen(EquipmentError::EmptySlot);
    if (selected->instanceId != expectedInstanceId)
        return FailStrengthen(EquipmentError::SnapshotMismatch);
    if (selected->expiresAtUnix > 0 &&
        selected->expiresAtUnix <= nowUnix)
        return FailStrengthen(EquipmentError::Expired);
    if (!selected->equipment || !selected->equipment->identified)
        return FailStrengthen(EquipmentError::NotIdentified);
    const EquipmentDefinition* spec =
        equipment.Find(selected->definitionId);
    if (!spec || !spec->approved)
        return FailStrengthen(EquipmentError::MissingDefinition);
    const std::uint16_t oldLevel = selected->equipment->upgradeLevel;
    if (oldLevel >= spec->pieceUpgradeTiers.size())
        return FailStrengthen(EquipmentError::MaxLevelReached);

    const PieceUpgradeTier& tier = spec->pieceUpgradeTiers[oldLevel];
    if (tier.level != static_cast<std::uint32_t>(oldLevel) + 1 ||
        tier.materialQuantity == 0 || tier.materialDefinitionId == 0)
        return FailStrengthen(EquipmentError::InvalidAttributes);
    if (trustedBoundCoinBalance < tier.boundCoinCost)
        return FailStrengthen(EquipmentError::InsufficientFunds);
    const auto amount = Domain::Count(
        inventory, items, Container::Bag,
        tier.materialDefinitionId, nowUnix);
    if (!amount || *amount < tier.materialQuantity)
        return FailStrengthen(EquipmentError::InsufficientMaterials);

    // The consumed materials and the upgraded piece are one candidate.
    const Proposal spent = Domain::ConsumeByDefinition(
        inventory, items, tier.materialDefinitionId,
        tier.materialQuantity, expectedRevision, nowUnix);
    if (!spent.Ok() || !spent.changed)
        return FailStrengthen(EquipmentError::InsufficientMaterials);
    State nextInventory = spent.candidate;
    EquipmentState nextEquipped = equipped;
    std::optional<Item>& nextItem = target.place == PieceLocation::Bag
        ? nextInventory.bag[target.index]
        : nextEquipped.worn[target.index];
    if (!nextItem || nextItem->instanceId != expectedInstanceId ||
        !nextItem->equipment ||
        nextItem->equipment->upgradeLevel != oldLevel)
        return FailStrengthen(EquipmentError::InvalidState);
    nextItem->equipment->upgradeLevel = tier.level;

    EquipmentProposal candidate = Complete(
        std::move(nextInventory), std::move(nextEquipped),
        items, equipment);
    if (!candidate.Ok()) return FailStrengthen(candidate.error);
    StrengthenPlan plan;
    plan.error = EquipmentError::None;
    plan.candidate = std::move(candidate);
    plan.boundCoinDebit = tier.boundCoinCost;
    plan.materialDefinitionId = tier.materialDefinitionId;
    plan.materialQuantity = tier.materialQuantity;
    return plan;
}

StrengthenPlan EquipmentAdvancement::PrepareStrengthen(
        const State& inventory, const EquipmentState& equipped,
        const Catalog& items, const EquipmentCatalog& equipment,
        EquipmentSlot slot, const std::string& expectedInstanceId,
        std::uint64_t expectedRevision, std::int64_t nowUnix,
        std::uint64_t trustedBoundCoinBalance) {
    const auto status = Check(inventory, equipped, items, equipment,
                              expectedRevision);
    if (status != EquipmentError::None) return FailStrengthen(status);
    if (nowUnix <= 0) return FailStrengthen(EquipmentError::InvalidState);
    const auto index = static_cast<std::size_t>(slot);
    if (index >= MainEquipmentSlots) return FailStrengthen(EquipmentError::InvalidSlot);
    const auto& item = equipped.worn[index];
    if (!item) return FailStrengthen(EquipmentError::EmptySlot);
    if (item->instanceId != expectedInstanceId)
        return FailStrengthen(EquipmentError::SnapshotMismatch);
    if (!item->equipment || !item->equipment->identified)
        return FailStrengthen(EquipmentError::NotIdentified);
    if (item->expiresAtUnix > 0 && item->expiresAtUnix <= nowUnix)
        return FailStrengthen(EquipmentError::Expired);
    const SlotStrengthenRules* policy = equipment.FindStrengthen(slot);
    if (!policy) return FailStrengthen(EquipmentError::MissingDefinition);
    const auto level = equipped.slotStrengthen[index];
    if (level >= policy->tiers.size())
        return FailStrengthen(EquipmentError::MaxLevelReached);
    const StrengthenTier& tier = policy->tiers[level];
    if (tier.boundCoinCost > trustedBoundCoinBalance)
        return FailStrengthen(EquipmentError::InsufficientFunds);

    State nextInventory = inventory;
    if (tier.materialQuantity) {
        const auto owned = Domain::Count(inventory, items, Container::Bag,
                                         tier.materialDefinitionId, nowUnix);
        if (!owned || *owned < tier.materialQuantity)
            return FailStrengthen(EquipmentError::InsufficientMaterials);
        const Proposal spent = Domain::ConsumeByDefinition(
            inventory, items, tier.materialDefinitionId, tier.materialQuantity,
            expectedRevision, nowUnix);
        if (!spent.Ok()) return FailStrengthen(EquipmentError::InsufficientMaterials);
        nextInventory = spent.candidate;
    } else {
        ++nextInventory.revision;
    }
    EquipmentState nextEquipped = equipped;
    nextEquipped.slotStrengthen[index] = tier.level;
    EquipmentProposal next = Complete(std::move(nextInventory),
                                      std::move(nextEquipped), items, equipment);
    if (!next.Ok()) return FailStrengthen(next.error);
    StrengthenPlan plan;
    plan.error = EquipmentError::None;
    plan.candidate = std::move(next);
    plan.boundCoinDebit = tier.boundCoinCost;
    plan.materialDefinitionId = tier.materialDefinitionId;
    plan.materialQuantity = tier.materialQuantity;
    return plan;
}

SalvagePlan EquipmentAdvancement::PrepareSalvage(
        const State& inventory, const EquipmentState& equipped,
        const Catalog& items, const EquipmentCatalog& equipment,
        const EquipmentSalvageCatalog& salvage, std::size_t bagSlot,
        const std::string& expectedInstanceId, std::uint64_t expectedRevision,
        std::int64_t nowUnix, ItemIdAllocator& ids) {
    const auto status = Check(inventory, equipped, items, equipment,
                              expectedRevision);
    if (status != EquipmentError::None) return FailSalvage(status);
    if (bagSlot >= inventory.unlockedBagSlots)
        return FailSalvage(EquipmentError::InvalidSlot);
    const auto& equippedItem = inventory.bag[bagSlot];
    if (!equippedItem) return FailSalvage(EquipmentError::EmptySlot);
    if (equippedItem->instanceId != expectedInstanceId)
        return FailSalvage(EquipmentError::SnapshotMismatch);
    if (nowUnix <= 0 || (equippedItem->expiresAtUnix > 0 &&
                        equippedItem->expiresAtUnix <= nowUnix))
        return FailSalvage(EquipmentError::Expired);
    if (!equippedItem->equipment || !equippedItem->equipment->identified ||
        equippedItem->quantity != 1)
        return FailSalvage(EquipmentError::NotIdentified);
    const SalvageRules* profile = salvage.Find(equippedItem->definitionId);
    if (!profile) return FailSalvage(EquipmentError::MissingDefinition);
    const auto it = std::find_if(profile->tiers.begin(), profile->tiers.end(),
        [&](const SalvageTier& tier) {
            return tier.rarity == equippedItem->equipment->rarity;
        });
    if (it == profile->tiers.end()) return FailSalvage(EquipmentError::MissingDefinition);
    const Definition* mat = items.Find(it->outputDefinitionId);
    if (!mat || mat->kind != Kind::Material)
        return FailSalvage(EquipmentError::MissingDefinition);
    const auto consumed = Domain::Consume(inventory, items,
        Slot{Container::Bag, bagSlot}, 1, expectedRevision, nowUnix);
    if (!consumed.Ok()) return FailSalvage(EquipmentError::InvalidState);
    State afterRemoval = consumed.candidate;
    afterRemoval.revision = expectedRevision; // one revision for the entire deal
    std::uint32_t remaining = it->quantity;
    std::vector<Item> outputs;
    while (remaining) {
        if (outputs.size() >= MaxContainerSlots)
            return FailSalvage(EquipmentError::NoSpace);
        Item grant;
        grant.instanceId = ids.NextInstanceId();
        grant.definitionId = it->outputDefinitionId;
        grant.quantity = std::min(remaining, mat->maxStack);
        grant.bound = equippedItem->bound;
        outputs.push_back(grant);
        remaining -= grant.quantity;
    }
    const auto grant = Domain::GrantBatch(afterRemoval, items, outputs,
                                         expectedRevision, nowUnix);
    if (!grant.Ok()) return FailSalvage(grant.error == Error::NoSpace
                    ? EquipmentError::NoSpace : EquipmentError::InvalidItem);
    EquipmentProposal next = Complete(State(grant.candidate),
        EquipmentState(equipped), items, equipment);
    if (!next.Ok()) return FailSalvage(next.error);
    SalvagePlan plan;
    plan.error = EquipmentError::None;
    plan.candidate = std::move(next);
    plan.consumedInstanceId = equippedItem->instanceId;
    plan.issuedItems = std::move(outputs);
    return plan;
}
} // namespace mistland::inventory
