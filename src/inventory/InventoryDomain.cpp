#include "inventory/InventoryDomain.h"

#include <algorithm>
#include <limits>
#include <unordered_set>
#include <utility>

namespace mistland::inventory {
namespace {
using Entry = std::optional<Item>;

bool ValidInstanceId(const std::string& value) {
    if (value.size() != 32 || value == std::string(32, '0')) return false;
    return std::all_of(value.begin(), value.end(), [](unsigned char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
    });
}

bool IsKindValid(Kind kind) {
    switch (kind) {
        case Kind::Consumable:
        case Kind::Material:
        case Kind::Gift:
        case Kind::Equipment:
        case Kind::Other: return true;
    }
    return false;
}

bool DefinitionValid(const Definition& def) {
    if (def.id == 0 || def.maxStack == 0 || !IsKindValid(def.kind)) return false;
    if ((!def.canDiscard && (def.canSell || def.canRecycle)) ||
        (!def.canSell && def.sellPrice != 0) ||
        (!def.canRecycle && (def.recycleType != 0 || def.recycleValue != 0)))
        return false;
    const auto& use = def.use;
    switch (use.family) {
        case UseFamily::None:
            if (use.legacyEffectId != 0 || use.cooldownGroup != 0 ||
                use.cooldownSeconds != 0 || use.dailyLimit != 0 ||
                use.allowMultiUse)
                return false;
            break;
        case UseFamily::Norex:
            if (def.kind != Kind::Consumable || use.legacyEffectId == 0)
                return false;
            break;
        case UseFamily::FixedGift:
        case UseFamily::RandomGift:
        case UseFamily::SelectGift:
            if (def.kind != Kind::Gift) return false;
            break;
        default:
            return false;
    }
    if (use.cooldownSeconds != 0 && use.cooldownGroup == 0)
        return false;
    if (def.kind == Kind::Equipment) return def.maxStack == 1 && !def.allowSplit;
    return true;
}

bool IsExpired(const Item& item, std::int64_t nowUnix) {
    return item.expiresAtUnix > 0 && item.expiresAtUnix <= nowUnix;
}

bool CanStore(const Item& item, const Definition& def) {
    return def.allowStorage && item.expiresAtUnix == 0;
}

bool CanMerge(const Item& src, const Item& dst, const Definition& def) {
    // Unlike legacy ignore_bind, never silently change trade restrictions.
    return def.kind != Kind::Equipment && def.maxStack > 1 &&
        !src.equipment && !dst.equipment &&
        src.definitionId == dst.definitionId && src.bound == dst.bound &&
        src.expiresAtUnix == 0 && dst.expiresAtUnix == 0 &&
        src.allocatedPrice == 0 && dst.allocatedPrice == 0;
}

bool ValidItem(const Item& item, const Catalog& catalog) {
    const Definition* def = catalog.Find(item.definitionId);
    if (!def || !ValidInstanceId(item.instanceId) || item.quantity == 0 ||
        item.quantity > def->maxStack || item.expiresAtUnix < 0) return false;
    if (def->kind == Kind::Equipment) {
        if (!item.equipment || item.quantity != 1 ||
            item.equipment->affixes.size() > MaxItemAffixes ||
            (!item.equipment->identified &&
             (item.equipment->rarity != 0 ||
              item.equipment->upgradeLevel != 0 ||
              !item.equipment->affixes.empty()))) return false;
        for (const AffixRoll& affix : item.equipment->affixes)
            if (affix.typeId == 0) return false;
    } else if (item.equipment) {
        return false;
    }
    return true;
}

Entry* GetSlot(State& state, Slot slot) {
    if (slot.container == Container::Bag)
        return slot.index < state.unlockedBagSlots ? &state.bag[slot.index] : nullptr;
    if (slot.container == Container::Storage)
        return slot.index < state.unlockedStorageSlots ? &state.storage[slot.index] : nullptr;
    return nullptr;
}

bool SameSlot(Slot a, Slot b) {
    return a.container == b.container && a.index == b.index;
}

Error StateError(const State& state, const Catalog& catalog,
                 std::uint64_t expectedRevision) {
    if (state.revision != expectedRevision) return Error::RevisionConflict;
    if (state.locked) return Error::Locked;
    if (state.revision == std::numeric_limits<std::uint64_t>::max())
        return Error::RevisionExhausted;
    return Domain::Validate(state, catalog);
}

Proposal Rejected(Error error) { return Proposal{error, {}, false}; }
Proposal Completed(State&& next) {
    ++next.revision;
    return Proposal{Error::None, std::move(next), true};
}
Proposal Unchanged(const State& state) { return Proposal{Error::None, state, false}; }

bool ExistsInstance(const State& state, const std::string& id) {
    for (const auto& item : state.bag)
        if (item && item->instanceId == id) return true;
    for (const auto& item : state.storage)
        if (item && item->instanceId == id) return true;
    return false;
}

std::uint64_t ShareOfPrice(std::uint64_t price, std::uint32_t part,
                           std::uint32_t total) {
    // Price*part may overflow. Compute the floor without multiplication overflow.
    return (price / total) * part + ((price % total) * part) / total;
}
} // namespace

bool Catalog::Register(Definition definition) {
    if (!DefinitionValid(definition)) return false;
    return definitions_.emplace(definition.id, definition).second;
}

const Definition* Catalog::Find(std::uint32_t id) const {
    auto found = definitions_.find(id);
    return found == definitions_.end() ? nullptr : &found->second;
}

Error Domain::Validate(const State& state, const Catalog& catalog) {
    if (state.schemaVersion != StateSchemaVersion) return Error::SchemaMismatch;
    if (state.bag.size() > MaxContainerSlots ||
        state.storage.size() > MaxContainerSlots ||
        state.unlockedBagSlots > state.bag.size() ||
        state.unlockedStorageSlots > state.storage.size())
        return Error::InvalidState;
    std::unordered_set<std::string> seen;
    auto check = [&](const std::vector<Entry>& entries,
                     std::size_t unlocked, bool storage) -> Error {
        for (std::size_t i = 0; i < entries.size(); ++i) {
            if (!entries[i]) continue;
            if (i >= unlocked) return Error::InvalidSlot;
            const Item& item = *entries[i];
            if (!ValidItem(item, catalog)) return Error::InvalidItem;
            if (!seen.insert(item.instanceId).second) return Error::DuplicateInstance;
            const Definition* def = catalog.Find(item.definitionId);
            if (storage && !CanStore(item, *def)) return Error::StorageDenied;
        }
        return Error::None;
    };
    Error result = check(state.bag, state.unlockedBagSlots, false);
    return result != Error::None ? result :
        check(state.storage, state.unlockedStorageSlots, true);
}

Proposal Domain::Move(const State& state, const Catalog& catalog,
                      Slot from, Slot to, std::uint64_t expectedRevision,
                      std::int64_t nowUnix) {
    Error check = StateError(state, catalog, expectedRevision);
    if (check != Error::None) return Rejected(check);
    if (SameSlot(from, to)) return Unchanged(state);
    State next = state;
    Entry* src = GetSlot(next, from);
    Entry* dst = GetSlot(next, to);
    if (!src || !dst) return Rejected(Error::InvalidSlot);
    if (!*src) return Rejected(Error::EmptySource);
    if (IsExpired(**src, nowUnix) || (*dst && IsExpired(**dst, nowUnix)))
        return Rejected(Error::Expired);
    const Definition* srcDef = catalog.Find((*src)->definitionId);
    if (to.container == Container::Storage && !CanStore(**src, *srcDef))
        return Rejected(Error::StorageDenied);
    if (*dst && from.container == Container::Storage) {
        const Definition* dstDef = catalog.Find((*dst)->definitionId);
        if (!CanStore(**dst, *dstDef)) return Rejected(Error::StorageDenied);
    }
    if (!*dst) {
        std::swap(*src, *dst);
        return Completed(std::move(next));
    }
    if (CanMerge(**src, **dst, *srcDef) &&
        (*dst)->quantity < srcDef->maxStack) {
        std::uint32_t room = srcDef->maxStack - (*dst)->quantity;
        std::uint32_t moved = std::min(room, (*src)->quantity);
        (*dst)->quantity += moved;
        (*src)->quantity -= moved;
        if ((*src)->quantity == 0) src->reset();
    } else {
        std::swap(*src, *dst);
    }
    return Completed(std::move(next));
}

// Partial drag/drop is distinct from Move: it cannot swap an occupied slot,
// and either the requested quantity transfers EXACTLY or nothing changes.
Proposal Domain::TransferAmount(
        const State& state, const Catalog& catalog, Slot from, Slot to,
        std::uint32_t amount, const std::string& expectedSourceInstanceId,
        std::uint32_t expectedSourceQuantity,
        const std::optional<std::string>& expectedDestinationInstanceId,
        std::uint64_t expectedRevision, std::int64_t nowUnix,
        ItemIdAllocator& ids) {
    Error check = StateError(state, catalog, expectedRevision);
    if (check != Error::None) return Rejected(check);
    if (nowUnix <= 0) return Rejected(Error::InvalidState);
    if (SameSlot(from, to)) return Rejected(Error::InvalidSlot);

    State next = state;
    Entry* src = GetSlot(next, from);
    Entry* dst = GetSlot(next, to);
    if (!src || !dst) return Rejected(Error::InvalidSlot);
    if (!*src) return Rejected(Error::EmptySource);
    if ((*src)->instanceId != expectedSourceInstanceId ||
        (*src)->quantity != expectedSourceQuantity ||
        expectedSourceQuantity == 0)
        return Rejected(Error::SnapshotMismatch);
    if (static_cast<bool>(*dst) !=
        static_cast<bool>(expectedDestinationInstanceId))
        return Rejected(Error::SnapshotMismatch);
    if (*dst && (*dst)->instanceId != *expectedDestinationInstanceId)
        return Rejected(Error::SnapshotMismatch);
    if (IsExpired(**src, nowUnix) ||
        (*dst && IsExpired(**dst, nowUnix)))
        return Rejected(Error::Expired);
    if (amount == 0 || amount >= (*src)->quantity)
        return Rejected(Error::InvalidAmount);

    const Definition* def = catalog.Find((*src)->definitionId);
    if (!def || def->kind == Kind::Equipment ||
        !def->allowSplit || (*src)->equipment)
        return Rejected(Error::NotSplittable);
    if (to.container == Container::Storage &&
        !CanStore(**src, *def))
        return Rejected(Error::StorageDenied);

    if (*dst) {
        // Never merge bound and unbound, priced and unpriced, or timed
        // items. Unlike a whole-stack Move, a partial action NEVER swaps.
        if (!CanMerge(**src, **dst, *def))
            return Rejected(Error::NotSplittable);
        if (amount > def->maxStack - (*dst)->quantity)
            return Rejected(Error::NoSpace);
        (*src)->quantity -= amount;
        (*dst)->quantity += amount;
    } else {
        const std::string newId = ids.NextInstanceId();
        if (!ValidInstanceId(newId) || ExistsInstance(state, newId))
            return Rejected(Error::DuplicateInstance);
        const std::uint32_t originalQuantity = (*src)->quantity;
        const std::uint64_t splitPrice =
            ShareOfPrice((*src)->allocatedPrice, amount, originalQuantity);
        Item separated = **src;
        separated.instanceId = newId;
        separated.quantity = amount;
        separated.allocatedPrice = splitPrice;
        (*src)->quantity -= amount;
        (*src)->allocatedPrice -= splitPrice;
        *dst = std::move(separated);
    }
    // All invariants (including storage eligibility and unique IDs) must
    // hold on the FINAL aggregate, not only on the input snapshot.
    check = Validate(next, catalog);
    if (check != Error::None) return Rejected(check);
    return Completed(std::move(next));
}

Proposal Domain::Split(const State& state, const Catalog& catalog,
                       Slot source, std::uint32_t amount,
                       std::uint64_t expectedRevision, std::int64_t nowUnix,
                       ItemIdAllocator& ids) {
    Error check = StateError(state, catalog, expectedRevision);
    if (check != Error::None) return Rejected(check);
    if (source.container != Container::Bag) return Rejected(Error::NotSplittable);
    State next = state;
    Entry* src = GetSlot(next, source);
    if (!src) return Rejected(Error::InvalidSlot);
    if (!*src) return Rejected(Error::EmptySource);
    Item original = **src;
    if (IsExpired(original, nowUnix)) return Rejected(Error::Expired);
    const Definition* def = catalog.Find(original.definitionId);
    if (!def->allowSplit || def->kind == Kind::Equipment || original.equipment)
        return Rejected(Error::NotSplittable);
    if (amount == 0 || amount >= original.quantity)
        return Rejected(Error::InvalidAmount);
    auto end = next.bag.begin() +
        static_cast<std::ptrdiff_t>(next.unlockedBagSlots);
    auto empty = std::find_if(next.bag.begin(), end,
                              [](const Entry& slot) { return !slot; });
    if (empty == end) return Rejected(Error::NoSpace);
    std::string id = ids.NextInstanceId();
    if (!ValidInstanceId(id) || ExistsInstance(state, id))
        return Rejected(Error::DuplicateInstance);
    Item separate = original;
    separate.instanceId = id;
    separate.quantity = amount;
    separate.allocatedPrice =
        ShareOfPrice(original.allocatedPrice, amount, original.quantity);
    (*src)->quantity -= amount;
    (*src)->allocatedPrice -= separate.allocatedPrice;
    *empty = std::move(separate);
    return Completed(std::move(next));
}

Proposal Domain::Grant(const State& state, const Catalog& catalog,
                       const Item& issuedItem, std::uint64_t expectedRevision,
                       std::int64_t nowUnix) {
    Error check = StateError(state, catalog, expectedRevision);
    if (check != Error::None) return Rejected(check);
    if (!ValidItem(issuedItem, catalog)) return Rejected(Error::InvalidItem);
    if (IsExpired(issuedItem, nowUnix)) return Rejected(Error::Expired);
    if (ExistsInstance(state, issuedItem.instanceId))
        return Rejected(Error::DuplicateInstance);
    State next = state;
    const Definition* def = catalog.Find(issuedItem.definitionId);
    std::uint32_t remaining = issuedItem.quantity;
    if (def->maxStack > 1 && !issuedItem.equipment) {
        for (std::size_t i = 0; i < next.unlockedBagSlots && remaining; ++i) {
            Entry& slot = next.bag[i];
            if (slot && CanMerge(issuedItem, *slot, *def) &&
                slot->quantity < def->maxStack) {
                std::uint32_t moved =
                    std::min(remaining, def->maxStack - slot->quantity);
                slot->quantity += moved;
                remaining -= moved;
            }
        }
    }
    if (remaining) {
        auto end = next.bag.begin() +
            static_cast<std::ptrdiff_t>(next.unlockedBagSlots);
        auto empty = std::find_if(next.bag.begin(), end,
                                  [](const Entry& slot) { return !slot; });
        if (empty == end) return Rejected(Error::NoSpace);
        Item newItem = issuedItem;
        newItem.quantity = remaining;
        *empty = std::move(newItem);
    }
    return Completed(std::move(next));
}

Proposal Domain::Consume(const State& state, const Catalog& catalog,
                         Slot source, std::uint32_t amount,
                         std::uint64_t expectedRevision, std::int64_t nowUnix) {
    Error check = StateError(state, catalog, expectedRevision);
    if (check != Error::None) return Rejected(check);
    State next = state;
    Entry* src = GetSlot(next, source);
    if (!src) return Rejected(Error::InvalidSlot);
    if (!*src) return Rejected(Error::EmptySource);
    if (IsExpired(**src, nowUnix)) return Rejected(Error::Expired);
    if (amount == 0 || amount > (*src)->quantity)
        return Rejected(Error::InvalidAmount);
    if (amount == (*src)->quantity) {
        src->reset();
    } else {
        std::uint32_t original = (*src)->quantity;
        std::uint64_t price =
            ShareOfPrice((*src)->allocatedPrice, amount, original);
        (*src)->quantity -= amount;
        (*src)->allocatedPrice -= price;
    }
    return Completed(std::move(next));
}

} // namespace mistland::inventory
