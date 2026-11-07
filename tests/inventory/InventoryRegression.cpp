#include "inventory/InventoryDomain.h"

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
        Domain::Sort(sortedState, catalog, Container::Bag, 42);
    Check(sorted.Ok() && sorted.candidate.revision == 43 &&
          sorted.candidate.bag[0]->quantity == 25 &&
          !sorted.candidate.bag[1], "sort compacted and merged");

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
} // namespace

int main() {
    try {
        VerifyPartialToEmptyStorage();
        VerifyMergeAndNoSpace();
        VerifySnapshotsAndBindings();
        VerifyPriceAndExpiration();
        VerifyIdsAndExpiryPurge();
        VerifyLegacyInventoryOperations();
        std::cout << "MistLand inventory regression checks passed\n";
        return 0;
    } catch (const std::exception& ex) {
        std::cerr << "MistLand inventory regression failed: "
                  << ex.what() << '\n';
        return 1;
    }
}
