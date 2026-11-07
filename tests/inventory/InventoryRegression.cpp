#include "inventory/InventoryDomain.h"
#include "inventory/InventoryCapacity.h"
#include "inventory/MySqlInventoryRepository.h"

#include <cstdint>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

using namespace mistland::inventory;

namespace {
void Check(bool condition, const char* what) {
    if (!condition) throw std::runtime_error(what);
}

std::string HexId(char digit) {
    return std::string(32, digit);
}
struct FixedAllocator final : ItemIdAllocator {
    std::string next = HexId('c');
    std::string NextInstanceId() override { return next; }
};

Catalog MakeCatalog() {
    Catalog catalog;
    Definition material;
    material.id = 1;
    material.kind = Kind::Material;
    material.maxStack = 100;
    material.allowSplit = true;
    material.allowStorage = true;
    Check(catalog.Register(material), "register material");

    Definition timed;
    timed.id = 2;
    timed.kind = Kind::Consumable;
    timed.maxStack = 100;
    timed.allowSplit = true;
    timed.allowStorage = true;
    Check(catalog.Register(timed), "register expirable item");
    return catalog;
}

Item MakeItem(char id, std::uint32_t type, std::uint32_t amount,
              bool bound = false, std::int64_t expiry = 0,
              std::uint64_t allocatedPrice = 0) {
    Item item;
    item.instanceId = HexId(id);
    item.definitionId = type;
    item.quantity = amount;
    item.bound = bound;
    item.expiresAtUnix = expiry;
    item.allocatedPrice = allocatedPrice;
    return item;
}
State MakeState() {
    State state;
    state.schemaVersion = StateSchemaVersion;
    state.revision = 42;
    state.unlockedBagSlots = 5;
    state.unlockedStorageSlots = 4;
    state.bag.resize(5);
    state.storage.resize(4);
    return state;
}
void CheckError(const Proposal& p, Error expected, const char* what) {
    Check(!p.Ok() && p.error == expected && !p.changed, what);
}
void VerifyPartialToEmptyStorage() {
    Catalog catalog = MakeCatalog();
    State original = MakeState();
    original.bag[0] = MakeItem('a', 1, 10);
    FixedAllocator ids;
    const Proposal proposed = Domain::TransferAmount(
        original, catalog, Slot{Container::Bag, 0},
        Slot{Container::Storage, 0}, 4, HexId('a'), 10,
        std::nullopt, 42, 100, ids);
    Check(proposed.Ok() && proposed.changed, "partial transfer successful");
    Check(proposed.candidate.revision == 43, "one inventory revision");
    Check(proposed.candidate.bag[0]->quantity == 6, "source keeps 6");
    Check(proposed.candidate.bag[0]->instanceId == HexId('a'), "same source id");
    Check(proposed.candidate.storage[0]->quantity == 4, "storage receives 4");
    Check(proposed.candidate.storage[0]->instanceId == HexId('c'), "new destination id");
    Check(original.bag[0]->quantity == 10 && !original.storage[0],
          "original stays immutable");
    Check(Domain::Validate(proposed.candidate, catalog) == Error::None,
          "transferred inventory valid");
}
void VerifyMergeAndNoSpace() {
    Catalog catalog = MakeCatalog();
    State original = MakeState();
    original.storage[0] = MakeItem('b', 1, 9);
    original.bag[0] = MakeItem('a', 1, 90);
    FixedAllocator ids;

    const Proposal merged = Domain::TransferAmount(
        original, catalog, Slot{Container::Storage, 0},
        Slot{Container::Bag, 0}, 4, HexId('b'), 9,
        std::optional<std::string>(HexId('a')), 42, 100, ids);
    Check(merged.Ok() && merged.candidate.bag[0]->quantity == 94 &&
          merged.candidate.storage[0]->quantity == 5, "merge exact quantity");
    Check(merged.candidate.bag[0]->instanceId == HexId('a'), "merge preserves dest ID");

    const Proposal noRoom = Domain::TransferAmount(
        original, catalog, Slot{Container::Storage, 0},
        Slot{Container::Bag, 0}, 11, HexId('b'), 9,
        std::optional<std::string>(HexId('a')), 42, 100, ids);
    CheckError(noRoom, Error::InvalidAmount, "source quantity bound");

    original.bag[0]->quantity = 99;
    const Proposal insufficient = Domain::TransferAmount(
        original, catalog, Slot{Container::Storage, 0},
        Slot{Container::Bag, 0}, 3, HexId('b'), 9,
        std::optional<std::string>(HexId('a')), 42, 100, ids);
    CheckError(insufficient, Error::NoSpace, "partial does not silently truncate");
    Check(original.storage[0]->quantity == 9 && original.bag[0]->quantity == 99,
          "overflow does not mutate original");
}
void VerifySnapshotsAndBindings() {
    Catalog catalog = MakeCatalog();
    State original = MakeState();
    original.bag[0] = MakeItem('a', 1, 10);
    original.storage[0] = MakeItem('b', 1, 20, true);
    FixedAllocator ids;
    auto transfer = [&](const std::string& id, std::uint32_t quantity,
                        const std::optional<std::string>& dst) {
        return Domain::TransferAmount(
            original, catalog, Slot{Container::Bag, 0},
            Slot{Container::Storage, 0}, 2, id, quantity,
            dst, 42, 100, ids);
    };
    CheckError(transfer(HexId('c'), 10, HexId('b')),
               Error::SnapshotMismatch, "source identity verified");
    CheckError(transfer(HexId('a'), 9, HexId('b')),
               Error::SnapshotMismatch, "source quantity verified");
    CheckError(transfer(HexId('a'), 10, std::nullopt),
               Error::SnapshotMismatch, "destination occupancy verified");
    CheckError(transfer(HexId('a'), 10, HexId('d')),
               Error::SnapshotMismatch, "destination identity verified");
    CheckError(transfer(HexId('a'), 10, HexId('b')),
               Error::NotSplittable, "bound and unbound never merge");
    CheckError(Domain::TransferAmount(original, catalog,
                Slot{Container::Bag, 0}, Slot{Container::Storage, 0},
                10, HexId('a'), 10, HexId('b'), 42, 100, ids),
               Error::InvalidAmount, "entire stack uses Move");
    CheckError(Domain::TransferAmount(original, catalog,
                Slot{Container::Bag, 0}, Slot{Container::Storage, 0},
                2, HexId('a'), 10, HexId('b'), 41, 100, ids),
               Error::RevisionConflict, "optimistic revision");
}
void VerifyPriceAndExpiration() {
    Catalog catalog = MakeCatalog();
    State state = MakeState();
    state.bag[0] = MakeItem('a', 1, 10, false, 0, 101);
    FixedAllocator ids;
    const Proposal price = Domain::TransferAmount(
        state, catalog, Slot{Container::Bag, 0},
        Slot{Container::Storage, 0}, 3, HexId('a'), 10,
        std::nullopt, 42, 100, ids);
    Check(price.Ok(), "priced stack split to empty storage");
    Check(price.candidate.bag[0]->allocatedPrice == 71 &&
          price.candidate.storage[0]->allocatedPrice == 30,
          "price conserved across split");

    state.bag[0] = MakeItem('a', 2, 10, false, 200);
    const Proposal denied = Domain::TransferAmount(
        state, catalog, Slot{Container::Bag, 0},
        Slot{Container::Storage, 0}, 3, HexId('a'), 10,
        std::nullopt, 42, 100, ids);
    CheckError(denied, Error::StorageDenied, "timed items cannot enter storage");

    const Proposal validBag = Domain::TransferAmount(
        state, catalog, Slot{Container::Bag, 0},
        Slot{Container::Bag, 1}, 3, HexId('a'), 10,
        std::nullopt, 42, 100, ids);
    Check(validBag.Ok() && validBag.candidate.bag[1]->expiresAtUnix == 200,
          "bag split retains expiration");
    const Proposal expired = Domain::TransferAmount(
        state, catalog, Slot{Container::Bag, 0},
        Slot{Container::Bag, 1}, 3, HexId('a'), 10,
        std::nullopt, 42, 200, ids);
    CheckError(expired, Error::Expired, "expiration enforced");
}
void VerifyLegacyInventoryOperations() {
    Catalog catalog = MakeCatalog();
    State state = MakeState();
    state.bag[0] = MakeItem('a', 1, 30);
    state.bag[1] = MakeItem('b', 1, 15);
    // Original Move merges whole compatible stacks with no new instance.
    const Proposal moved = Domain::Move(
        state, catalog, Slot{Container::Bag, 1},
        Slot{Container::Bag, 0}, 42, 100);
    Check(moved.Ok() && moved.candidate.bag[0]->quantity == 45 &&
          !moved.candidate.bag[1] && moved.candidate.revision == 43,
          "whole-stack merge unchanged");

    FixedAllocator ids;
    const Proposal split = Domain::Split(
        state, catalog, Slot{Container::Bag, 0}, 7, 42, 100, ids);
    Check(split.Ok() && split.candidate.bag[0]->quantity == 23 &&
          split.candidate.bag[2]->quantity == 7 &&
          split.candidate.bag[2]->instanceId == HexId('c'),
          "original bag split preserved");

    State sortedState = MakeState();
    sortedState.bag[0] = MakeItem('a', 1, 12);
    sortedState.bag[3] = MakeItem('b', 1, 13);
    const Proposal sorted =
        Domain::Sort(sortedState, catalog, Container::Bag, 42,
                     100, 0, LegacySortCooldownSeconds);
    Check(sorted.Ok() && sorted.candidate.revision == 43 &&
          sorted.candidate.bag[0]->quantity == 25 &&
          !sorted.candidate.bag[1], "sort compacted and merged");
    const Proposal tooSoon = Domain::Sort(
        sortedState, catalog, Container::Bag, 42,
        101, 100, LegacySortCooldownSeconds);
    CheckError(tooSoon, Error::CooldownActive, "sort cooldown 2 seconds");
    const Proposal boundary = Domain::Sort(
        sortedState, catalog, Container::Bag, 42,
        102, 100, LegacySortCooldownSeconds);
    Check(boundary.Ok() && boundary.candidate.bag[0]->quantity == 25,
          "sort permitted at cooldown boundary");
    CheckError(Domain::Sort(sortedState, catalog, Container::Bag, 42,
                            99, 100, LegacySortCooldownSeconds),
               Error::InvalidState, "reject future last sort timestamp");
    CheckError(Domain::Sort(sortedState, catalog, Container::Bag, 42,
                            101, 0, 0),
               Error::InvalidState, "reject disabled cooldown");

    State storage = MakeState();
    storage.bag[0] = MakeItem('a', 1, 70);
    storage.storage[0] = MakeItem('b', 1, 30);
    const Proposal withdrawn =
        Domain::TakeAllFromStorage(storage, catalog, 42, 100);
    Check(withdrawn.Ok() && withdrawn.candidate.bag[0]->quantity == 100 &&
          !withdrawn.candidate.storage[0] &&
          withdrawn.candidate.revision == 43,
          "withdraw all uses one revision");
    Check(storage.storage[0]->quantity == 30,
          "withdraw does not mutate original");

    const std::vector<Item> gifts{
        MakeItem('c', 1, 2), MakeItem('d', 1, 3)
    };
    const Proposal granted =
        Domain::GrantBatch(storage, catalog, gifts, 42, 100);
    Check(granted.Ok() && granted.candidate.bag[0]->quantity == 75 &&
          granted.candidate.revision == 43, "batch grant one revision");
}

void VerifyIdsAndExpiryPurge() {
    Catalog catalog = MakeCatalog();
    State state = MakeState();
    state.bag[0] = MakeItem('a', 2, 8, false, 100);
    state.bag[2] = MakeItem('b', 1, 5);
    FixedAllocator ids;
    ids.next = HexId('b');
    CheckError(Domain::TransferAmount(
        state, catalog, Slot{Container::Bag, 0},
        Slot{Container::Bag, 1}, 2, HexId('a'), 8,
        std::nullopt, 42, 90, ids),
        Error::DuplicateInstance, "generated ID must be globally unique");

    const Domain::CleanupResult cleaned =
        Domain::PurgeExpired(state, catalog, 42, 100);
    Check(cleaned.Ok() && cleaned.changed, "expired removed");
    Check(cleaned.candidate.revision == 43, "cleanup one revision");
    Check(!cleaned.candidate.bag[0] &&
          cleaned.candidate.bag[2]->quantity == 5, "other item preserved");
    Check(cleaned.removed.size() == 1 &&
          cleaned.removed[0].instanceId == HexId('a') &&
          cleaned.removed[0].definitionId == 2 &&
          cleaned.removed[0].quantity == 8 &&
          cleaned.removed[0].expiresAtUnix == 100,
          "expiry evidence retained");
    Check(state.bag[0]->quantity == 8, "original expired item intact");

    const Domain::CleanupResult again =
        Domain::PurgeExpired(cleaned.candidate, catalog, 43, 100);
    Check(again.Ok() && !again.changed && again.removed.empty() &&
          again.candidate.revision == 43, "second cleanup idempotent");
    const Domain::CleanupResult stale =
        Domain::PurgeExpired(state, catalog, 41, 100);
    Check(!stale.Ok() && stale.error == Error::RevisionConflict,
          "cleanup rejects stale snapshot");
    state.locked = true;
    const Domain::CleanupResult locked =
        Domain::PurgeExpired(state, catalog, 42, 100);
    Check(!locked.Ok() && locked.error == Error::Locked,
          "locked inventory cannot be purged");
}
void VerifyRewardDeliveryAndPlayerIntent() {
    // No player route should ever reach a minting or bare-consumption call.
    Check(IsPlayerInventoryIntent(InventoryOperationKind::Move) &&
          IsPlayerInventoryIntent(InventoryOperationKind::Split) &&
          !IsPlayerInventoryIntent(InventoryOperationKind::Grant) &&
          !IsPlayerInventoryIntent(InventoryOperationKind::Consume),
          "client actions cannot mint or consume without gameplay executor");

    Catalog catalog = MakeCatalog();
    State original = MakeState();
    // The first reward merges into an existing non-full stack, but the
    // second must fail because every slot is occupied. No partial grant.
    original.bag[0] = MakeItem('a', 1, 90);
    original.bag[1] = MakeItem('b', 1, 100);
    original.bag[2] = MakeItem('c', 1, 100);
    original.bag[3] = MakeItem('d', 1, 100);
    original.bag[4] = MakeItem('e', 1, 100);
    const std::vector<Item> rewards{
        MakeItem('f', 1, 10), MakeItem('9', 1, 3)
    };
    const Proposal full = Domain::GrantBatch(
        original, catalog, rewards, 42, 100);
    CheckError(full, Error::NoSpace,
               "full bag does not partially grant rewards");
    Check(original.revision == 42 &&
          original.bag[0]->quantity == 90 &&
          original.bag[4]->quantity == 100,
          "rejected reward batch preserves original inventory");

    // One free slot is still insufficient if a second distinct reward is
    // ineligible for merge. No automatic mail without a real mailbox.
    State oneFree = original;
    oneFree.bag[4].reset();
    const Proposal insufficient = Domain::GrantBatch(
        oneFree, catalog,
        {MakeItem('f', 1, 10), MakeItem('9', 2, 1),
         MakeItem('8', 2, 1, true)},
        42, 100);
    CheckError(insufficient, Error::NoSpace,
               "mixed reward batch is all-or-nothing");
    Check(oneFree.revision == 42 && !oneFree.bag[4] &&
          oneFree.bag[0]->quantity == 90,
          "no inventory mutation on reward overflow");

    // A repeated ID inside one reward list is never minted twice.
    const Proposal duplicates = Domain::GrantBatch(
        oneFree, catalog,
        {MakeItem('f', 1, 5), MakeItem('f', 2, 1)},
        42, 100);
    CheckError(duplicates, Error::DuplicateInstance,
               "batch cannot reissue the same instance ID");
}

void VerifyInventoryCapacityExpansion() {
    Catalog catalog = MakeCatalog();
    CapacityExpansionCatalog policies;
    const auto bagLegacy = CapacityExpansionCatalog::LegacyReference(
        Container::Bag, 118, 142);
    Check(bagLegacy.has_value() && !bagLegacy->approved &&
          bagLegacy->materialDefinitionId == 26914u &&
          bagLegacy->materialCostPerSlot.size() == 24 &&
          bagLegacy->materialCostPerSlot[0] == 1 &&
          bagLegacy->materialCostPerSlot[2] == 2 &&
          bagLegacy->materialCostPerSlot[22] == 3,
          "legacy bag tier transitions 120 and 140");
    const auto storageLegacy = CapacityExpansionCatalog::LegacyReference(
        Container::Storage, 38, 62);
    Check(storageLegacy.has_value() && !storageLegacy->approved &&
          storageLegacy->materialDefinitionId == 26915u &&
          storageLegacy->materialCostPerSlot[0] == 1 &&
          storageLegacy->materialCostPerSlot[2] == 2 &&
          storageLegacy->materialCostPerSlot[22] == 3,
          "legacy storage tier transitions 40 and 60");
    Check(!policies.Register(*bagLegacy, catalog),
          "legacy reference not auto-approved");
    CapacityExpansionPolicy noDefinition = *bagLegacy;
    noDefinition.approved = true;
    Check(!policies.Register(noDefinition, catalog),
          "legacy material not in current catalog must be denied");
    Check(!CapacityExpansionCatalog::LegacyReference(
              Container::Bag, 4, MaxContainerSlots + 1).has_value(),
          "invalid capacity cap rejected");

    CapacityExpansionPolicy bagPolicy;
    bagPolicy.target = Container::Bag;
    bagPolicy.firstUnlockedSlots = 5;
    bagPolicy.materialDefinitionId = 1;
    bagPolicy.materialCostPerSlot = {2, 3, 4, 5};
    bagPolicy.approved = true;
    Check(policies.Register(bagPolicy, catalog),
          "register approved bag expansion");
    Check(!policies.Register(bagPolicy, catalog),
          "duplicate bag policy is rejected");

    CapacityExpansionPolicy storagePolicy;
    storagePolicy.target = Container::Storage;
    storagePolicy.firstUnlockedSlots = 4;
    storagePolicy.materialDefinitionId = 1;
    storagePolicy.materialCostPerSlot = {4, 5, 6};
    storagePolicy.approved = true;
    Check(policies.Register(storagePolicy, catalog),
          "register approved storage expansion");

    CapacityExpansionPolicy invalidPolicy = bagPolicy;
    invalidPolicy.target = Container::Storage;
    invalidPolicy.materialCostPerSlot = {0};
    Check(!policies.Register(invalidPolicy, catalog),
          "zero-price slot is never granted");

    State original = MakeState();
    original.bag[0] = MakeItem('a', 1, 20, false);
    original.bag[1] = MakeItem('b', 1, 5, true);
    const CapacityExpansionPlan bag =
        InventoryCapacity::PrepareExpand(
            original, catalog, policies, Container::Bag, 2, 42, 100);
    Check(bag.Ok() && bag.changed &&
          bag.beforeSlots == 5 && bag.afterSlots == 7 &&
          bag.consumedMaterialQuantity == 5 &&
          bag.materialDefinitionId == 1,
          "two-slot capacity expansion uses full per-slot costs");
    Check(bag.candidate.revision == 43 &&
          bag.candidate.unlockedBagSlots == 7 &&
          bag.candidate.bag.size() >= 7 &&
          !bag.candidate.bag[5] && !bag.candidate.bag[6],
          "new unlocked slots are empty and revision increments once");
    Check(!bag.candidate.bag[1] &&
          bag.candidate.bag[0]->quantity == 20,
          "bound expansion materials consumed before unbound");
    Check(original.bag[1]->quantity == 5 &&
          original.unlockedBagSlots == 5,
          "expansion never mutates the input snapshot");
    Check(Domain::Validate(bag.candidate, catalog) == Error::None,
          "expanded state remains valid");

    const CapacityExpansionPlan next =
        InventoryCapacity::PrepareExpand(
            bag.candidate, catalog, policies,
            Container::Bag, 1, 43, 100);
    Check(next.Ok() && next.candidate.unlockedBagSlots == 8 &&
          next.consumedMaterialQuantity == 4 &&
          next.candidate.bag[0]->quantity == 16,
          "second expansion pays only for next slot");

    const CapacityExpansionPlan storage =
        InventoryCapacity::PrepareExpand(
            original, catalog, policies,
            Container::Storage, 2, 42, 100);
    Check(storage.Ok() && storage.candidate.unlockedStorageSlots == 6 &&
          storage.candidate.storage.size() >= 6 &&
          storage.candidate.unlockedBagSlots == 5 &&
          storage.consumedMaterialQuantity == 9,
          "storage slots also consume materials FROM bag");

    const CapacityExpansionPlan tooMany =
        InventoryCapacity::PrepareExpand(
            original, catalog, policies, Container::Bag, 5, 42, 100);
    Check(!tooMany.Ok() && tooMany.error == Error::NoSpace,
          "cannot exceed configured capacity");

    const CapacityExpansionPlan stale =
        InventoryCapacity::PrepareExpand(
            original, catalog, policies, Container::Bag, 1, 41, 100);
    Check(!stale.Ok() && stale.error == Error::RevisionConflict,
          "expansion rejects stale revision");

    State low = original;
    low.bag[0]->quantity = 1;
    low.bag[1].reset();
    const CapacityExpansionPlan insufficient =
        InventoryCapacity::PrepareExpand(
            low, catalog, policies, Container::Bag, 2, 42, 100);
    Check(!insufficient.Ok() &&
          insufficient.error == Error::InvalidAmount &&
          low.unlockedBagSlots == 5 && low.bag[0]->quantity == 1,
          "cannot unlock capacity without all materials");

    State locked = original;
    locked.locked = true;
    const CapacityExpansionPlan blocked =
        InventoryCapacity::PrepareExpand(
            locked, catalog, policies, Container::Bag, 1, 42, 100);
    Check(!blocked.Ok() && blocked.error == Error::Locked,
          "locked inventory cannot expand");

    const CapacityExpansionPlan empty =
        InventoryCapacity::PrepareExpand(
            original, catalog, policies, Container::Bag, 0, 42, 100);
    Check(!empty.Ok() && empty.error == Error::InvalidAmount,
          "zero new slots rejected");

    CapacityExpansionCatalog emptyPolicies;
    const CapacityExpansionPlan unauthorized =
        InventoryCapacity::PrepareExpand(
            original, catalog, emptyPolicies, Container::Bag, 1, 42, 100);
    Check(!unauthorized.Ok() && unauthorized.error == Error::ActionDenied,
          "policy-free expansion fails closed");
}

} // namespace

int main() {
    try {
        VerifyPartialToEmptyStorage();
        VerifyMergeAndNoSpace();
        VerifySnapshotsAndBindings();
        VerifyPriceAndExpiration();
        VerifyIdsAndExpiryPurge();
        VerifyLegacyInventoryOperations();
        VerifyInventoryCapacityExpansion();
        VerifyRewardDeliveryAndPlayerIntent();
        std::cout << "MistLand inventory regression checks passed\n";
        return 0;
    } catch (const std::exception& ex) {
        std::cerr << "MistLand inventory regression failed: "
                  << ex.what() << '\n';
        return 1;
    }
}
