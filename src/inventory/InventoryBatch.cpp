#include "inventory/InventoryDomain.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <unordered_set>
#include <utility>
#include <vector>

namespace mistland::inventory {
namespace {
using Entry = std::optional<Item>;

Error Precheck(const State& state, const Catalog& catalog,
               std::uint64_t revision) {
    if (state.revision != revision) return Error::RevisionConflict;
    if (state.locked) return Error::Locked;
    if (revision == std::numeric_limits<std::uint64_t>::max())
        return Error::RevisionExhausted;
    return Domain::Validate(state, catalog);
}

Proposal Fail(Error error) { return Proposal{error, {}, false}; }
Proposal Unchanged(const State& state) {
    return Proposal{Error::None, state, false};
}
Proposal Complete(State&& next, std::uint64_t originalRevision) {
    next.revision = originalRevision + 1;
    return Proposal{Error::None, std::move(next), true};
}

bool Expired(const Item& item, std::int64_t nowUnix) {
    return item.expiresAtUnix > 0 && item.expiresAtUnix <= nowUnix;
}

bool CanMerge(const Item& from, const Item& to, const Catalog& catalog) {
    const Definition* def = catalog.Find(from.definitionId);
    return def && def->kind != Kind::Equipment && def->maxStack > 1 &&
           from.definitionId == to.definitionId &&
           from.bound == to.bound && !from.equipment && !to.equipment &&
           from.expiresAtUnix == 0 && to.expiresAtUnix == 0 &&
           from.allocatedPrice == 0 && to.allocatedPrice == 0;
}

bool SameEntries(const std::vector<Entry>& original,
                 const std::vector<Entry>& sorted, std::size_t count) {
    for (std::size_t i = 0; i < count; ++i) {
        if (static_cast<bool>(original[i]) != static_cast<bool>(sorted[i]))
            return false;
        if (original[i] &&
            (original[i]->instanceId != sorted[i]->instanceId ||
             original[i]->quantity != sorted[i]->quantity ||
             original[i]->allocatedPrice != sorted[i]->allocatedPrice))
            return false;
    }
    return true;
}
} // namespace

Proposal Domain::Sort(const State& state, const Catalog& catalog,
                      Container container, std::uint64_t expectedRevision,
                      std::int64_t nowUnix, std::int64_t lastSortAtUnix,
                      std::uint32_t cooldownSeconds) {
    const Error err = Precheck(state, catalog, expectedRevision);
    if (err != Error::None) return Fail(err);
    if (container != Container::Bag && container != Container::Storage)
        return Fail(Error::InvalidSlot);
    if (nowUnix <= 0 || lastSortAtUnix < 0 || lastSortAtUnix > nowUnix ||
        cooldownSeconds == 0)
        return Fail(Error::InvalidState);
    // Both timestamps are nonnegative, and nowUnix >= lastSortAtUnix.
    // No timestamp in a client request can override this check.
    if (lastSortAtUnix != 0 &&
        nowUnix - lastSortAtUnix <
            static_cast<std::int64_t>(cooldownSeconds))
        return Fail(Error::CooldownActive);

    State next = state;
    auto& slots = container == Container::Bag ? next.bag : next.storage;
    const std::size_t unlocked = container == Container::Bag
                               ? state.unlockedBagSlots
                               : state.unlockedStorageSlots;

    // Unlike the legacy ignore_bind option, tradeable items never become
    // bound merely because a sort has merged two stacks.
    for (std::size_t i = 0; i < unlocked; ++i) {
        if (!slots[i]) continue;
        const Definition* def = catalog.Find(slots[i]->definitionId);
        if (!def || slots[i]->quantity >= def->maxStack) continue;
        for (std::size_t j = i + 1; j < unlocked; ++j) {
            if (!slots[j] || !CanMerge(*slots[j], *slots[i], catalog)) continue;
            const std::uint32_t room = def->maxStack - slots[i]->quantity;
            const std::uint32_t amount = std::min(room, slots[j]->quantity);
            slots[i]->quantity += amount;
            slots[j]->quantity -= amount;
            if (slots[j]->quantity == 0) slots[j].reset();
            if (slots[i]->quantity == def->maxStack) break;
        }
    }

    std::vector<Item> ordered;
    ordered.reserve(unlocked);
    for (std::size_t i = 0; i < unlocked; ++i)
        if (slots[i]) ordered.push_back(std::move(*slots[i]));
    std::sort(ordered.begin(), ordered.end(), [](const Item& lhs,
                                                 const Item& rhs) {
        if (lhs.definitionId != rhs.definitionId)
            return lhs.definitionId < rhs.definitionId;
        if (lhs.bound != rhs.bound) return !lhs.bound;
        if (lhs.quantity != rhs.quantity) return lhs.quantity > rhs.quantity;
        return lhs.instanceId < rhs.instanceId;
    });
    for (std::size_t i = 0; i < unlocked; ++i) {
        if (i < ordered.size()) slots[i] = std::move(ordered[i]);
        else slots[i].reset();
    }
    const auto& before = container == Container::Bag ? state.bag : state.storage;
    if (SameEntries(before, slots, unlocked)) return Unchanged(state);
    return Complete(std::move(next), state.revision);
}

Proposal Domain::GrantBatch(const State& state, const Catalog& catalog,
                            const std::vector<Item>& items,
                            std::uint64_t expectedRevision,
                            std::int64_t nowUnix) {
    const Error err = Precheck(state, catalog, expectedRevision);
    if (err != Error::None) return Fail(err);
    if (items.empty()) return Unchanged(state);
    if (items.size() > MaxContainerSlots) return Fail(Error::InvalidAmount);

    std::unordered_set<std::string> issued;
    for (const Item& item : items)
        if (!issued.insert(item.instanceId).second)
            return Fail(Error::DuplicateInstance);

    State next = state;
    for (const Item& item : items) {
        Proposal part = Grant(next, catalog, item, next.revision, nowUnix);
        if (!part.Ok()) return Fail(part.error); // No partial batch.
        next = std::move(part.candidate);
        // Publish only a single new revision, even after many internal moves.
        next.revision = state.revision;
    }
    return Complete(std::move(next), state.revision);
}

Proposal Domain::ConsumeByDefinition(const State& state, const Catalog& catalog,
                                     std::uint32_t definitionId,
                                     std::uint64_t amount,
                                     std::uint64_t expectedRevision,
                                     std::int64_t nowUnix) {
    const Error err = Precheck(state, catalog, expectedRevision);
    if (err != Error::None) return Fail(err);
    const Definition* def = catalog.Find(definitionId);
    if (!def) return Fail(Error::InvalidDefinition);
    // Equipment destruction requires explicit, audited equipment rules.
    if (def->kind == Kind::Equipment) return Fail(Error::InvalidItem);
    if (amount == 0) return Fail(Error::InvalidAmount);
    State next = state;
    std::uint64_t remaining = amount;

    // Consume bound stacks first, keeping freely tradeable items when possible.
    for (const bool bound : {true, false}) {
        for (std::size_t i = 0; i < next.unlockedBagSlots && remaining; ++i) {
            auto& entry = next.bag[i];
            if (!entry || entry->definitionId != definitionId ||
                entry->bound != bound || Expired(*entry, nowUnix)) continue;
            const std::uint32_t take = static_cast<std::uint32_t>(
                std::min(remaining, static_cast<std::uint64_t>(entry->quantity)));
            Proposal part = Consume(next, catalog, Slot{Container::Bag, i},
                                    take, next.revision, nowUnix);
            if (!part.Ok()) return Fail(part.error);
            next = std::move(part.candidate);
            next.revision = state.revision;
            remaining -= take;
        }
    }
    if (remaining) return Fail(Error::InvalidAmount);
    return Complete(std::move(next), state.revision);
}

Proposal Domain::TakeAllFromStorage(const State& state,
                                    const Catalog& catalog,
                                    std::uint64_t expectedRevision,
                                    std::int64_t nowUnix) {
    const Error err = Precheck(state, catalog, expectedRevision);
    if (err != Error::None) return Fail(err);
    State next = state;
    bool changed = false;
    // Withdraw all or reject; never stop halfway as the legacy code did.
    for (std::size_t i = 0; i < next.unlockedStorageSlots; ++i) {
        auto& src = next.storage[i];
        if (!src) continue;
        if (Expired(*src, nowUnix)) return Fail(Error::Expired);
        changed = true;
        const Definition* def = catalog.Find(src->definitionId);
        if (!def) return Fail(Error::InvalidDefinition);
        for (std::size_t j = 0; j < next.unlockedBagSlots && src; ++j) {
            auto& dst = next.bag[j];
            if (!dst || !CanMerge(*src, *dst, catalog) ||
                dst->quantity >= def->maxStack) continue;
            const std::uint32_t transfer =
                std::min(src->quantity, def->maxStack - dst->quantity);
            dst->quantity += transfer;
            src->quantity -= transfer;
            if (!src->quantity) src.reset();
        }
        if (!src) continue;
        auto end = next.bag.begin() +
            static_cast<std::ptrdiff_t>(next.unlockedBagSlots);
        auto empty = std::find_if(next.bag.begin(), end,
                                  [](const Entry& entry) { return !entry; });
        if (empty == end) return Fail(Error::NoSpace);
        *empty = std::move(src);
        src.reset();
    }
    if (!changed) return Unchanged(state);
    return Complete(std::move(next), state.revision);
}

Domain::CleanupResult Domain::PurgeExpired(
        const State& state, const Catalog& catalog,
        std::uint64_t expectedRevision, std::int64_t nowUnix) {
    CleanupResult result;
    const Error err = Precheck(state, catalog, expectedRevision);
    if (err != Error::None) {
        result.error = err;
        return result;
    }
    if (nowUnix <= 0) {
        result.error = Error::InvalidState;
        return result;
    }
    State next = state;
    for (std::size_t i = 0; i < next.unlockedBagSlots; ++i) {
        auto& entry = next.bag[i];
        if (!entry || !Expired(*entry, nowUnix)) continue;
        result.removed.push_back(ExpiredRemoval{
            entry->instanceId, entry->definitionId,
            entry->quantity, entry->bound,
            entry->expiresAtUnix, entry->allocatedPrice
        });
        entry.reset();
    }
    if (result.removed.empty()) {
        result.error = Error::None;
        result.candidate = state;
        result.changed = false;
        return result;
    }
    const Error valid = Validate(next, catalog);
    if (valid != Error::None) {
        result.removed.clear();
        result.error = valid;
        return result;
    }
    ++next.revision;
    result.error = Error::None;
    result.changed = true;
    result.candidate = std::move(next);
    return result;
}

std::optional<std::uint64_t> Domain::Count(
        const State& state, const Catalog& catalog,
        Container container, std::uint32_t definitionId,
        std::int64_t nowUnix) {
    if (Validate(state, catalog) != Error::None ||
        !catalog.Find(definitionId)) return std::nullopt;
    if (container != Container::Bag && container != Container::Storage)
        return std::nullopt;
    const auto& slots = container == Container::Bag ? state.bag : state.storage;
    const std::size_t unlocked = container == Container::Bag
        ? state.unlockedBagSlots : state.unlockedStorageSlots;
    std::uint64_t count = 0;
    for (std::size_t i = 0; i < unlocked; ++i)
        if (slots[i] && slots[i]->definitionId == definitionId &&
            !Expired(*slots[i], nowUnix)) count += slots[i]->quantity;
    return count;
}
} // namespace mistland::inventory
