#include "inventory/ItemLifecycle.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <set>
#include <utility>
#include <vector>

namespace mistland::inventory {
namespace {

Error BeforeAction(const State& s, const Catalog& c, std::uint64_t revision) {
    if (s.revision != revision) return Error::RevisionConflict;
    if (s.locked) return Error::Locked;
    if (revision == std::numeric_limits<std::uint64_t>::max())
        return Error::RevisionExhausted;
    return Domain::Validate(s, c);
}
const Item* At(const State& s, Slot slot) {
    if (slot.container == Container::Bag) {
        return slot.index < s.unlockedBagSlots && s.bag[slot.index]
            ? &*s.bag[slot.index] : nullptr;
    }
    if (slot.container == Container::Storage) {
        return slot.index < s.unlockedStorageSlots && s.storage[slot.index]
            ? &*s.storage[slot.index] : nullptr;
    }
    return nullptr;
}
bool ValidSlot(const State& s, Slot slot) {
    return (slot.container == Container::Bag &&
            slot.index < s.unlockedBagSlots) ||
           (slot.container == Container::Storage &&
            slot.index < s.unlockedStorageSlots);
}
bool Expired(const Item& item, std::int64_t now) {
    return item.expiresAtUnix > 0 && item.expiresAtUnix <= now;
}
std::pair<unsigned, std::size_t> Key(Slot s) {
    return {static_cast<unsigned>(s.container), s.index};
}
bool ValidSnapshot(const Item& item, const std::string& id,
                   std::uint32_t expectedQuantity) {
    return !id.empty() && item.instanceId == id &&
           expectedQuantity > 0 && item.quantity == expectedQuantity;
}
Error RewardFor(const Item& item, const Definition& def,
                Disposition method, std::uint32_t amount,
                RewardCredit& out) {
    out.amount = 0;
    if (!def.canDiscard) return Error::ActionDenied;
    // The legacy Knapsack::DiscardSell calls GetSellPrice(nullptr), so
    // selling common equipment uses the approved BASE catalog price.
    // It does NOT multiply by the item's upgradeLevel (that alternate
    // Equipment::GetSellPrice(param) path was not used by DiscardSell).
    // Equipments are validated against EquipmentCatalog by the caller.
    if (item.equipment && method != Disposition::Sell)
        return Error::RequiresSubsystem;
    if (item.equipment && def.kind != Kind::Equipment)
        return Error::InvalidItem;
    if (method == Disposition::Sell) {
        if (!def.canSell) return Error::ActionDenied;
        out.resource = ResourceType::BoundCoin;
        if (def.sellPrice > std::numeric_limits<std::uint64_t>::max() / amount)
            return Error::RewardOverflow;
        out.amount = def.sellPrice * amount;
        return Error::None;
    }
    if (method != Disposition::Recycle || !def.canRecycle)
        return Error::ActionDenied;
    // Complex equipment/pet deconstruction returns items or invokes other
    // subsystems. Never silently convert it into generic currency.
    switch (def.recycleType) {
        case 0: return Error::None; // Explicitly permitted no-yield recycle.
        case 3: out.resource = ResourceType::LingJing; break;
        case 5: out.resource = ResourceType::XiuWei; break;
        case 6:
            out.resource = ResourceType::MoJing;
            break;
        case 14: out.resource = ResourceType::ChuanShiFragment; break;
        default: return Error::RequiresSubsystem;
    }
    if (def.recycleValue > std::numeric_limits<std::uint64_t>::max() / amount)
        return Error::RewardOverflow;
    out.amount = def.recycleValue * amount;
    return Error::None;
}
Error AddReward(std::vector<RewardCredit>& credits, const RewardCredit& reward) {
    if (reward.amount == 0) return Error::None;
    auto it = std::find_if(credits.begin(), credits.end(),
                           [&](const RewardCredit& r) {
                               return r.resource == reward.resource;
                           });
    if (it == credits.end()) credits.push_back(reward);
    else {
        if (reward.amount > std::numeric_limits<std::uint64_t>::max() -
                                it->amount)
            return Error::RewardOverflow;
        it->amount += reward.amount;
    }
    return Error::None;
}
DispositionPlan RejectDisposition(Error err) {
    DispositionPlan out;
    out.error = err;
    return out;
}
Proposal RejectConsume(Error err) { return Proposal{err, {}, false}; }
} // namespace

DispositionPlan ItemLifecycle::PrepareDisposition(
        const State& state, const EquipmentState& equipped,
        const Catalog& catalog, const EquipmentCatalog& equipment,
        const std::vector<DispositionLine>& lines,
        std::uint64_t expectedRevision, std::int64_t nowUnix) {
    Error err = BeforeAction(state, catalog, expectedRevision);
    if (err != Error::None) return RejectDisposition(err);
    if (EquipmentDomain::Validate(state, equipped, catalog, equipment) !=
        EquipmentError::None)
        return RejectDisposition(Error::InvalidState);
    if (lines.empty() || lines.size() > MaxContainerSlots)
        return RejectDisposition(Error::InvalidAmount);

    std::set<std::pair<unsigned, std::size_t>> seen;
    DispositionPlan plan;
    plan.error = Error::None;
    State next = state;
    for (const DispositionLine& req : lines) {
        if (!ValidSlot(state, req.slot) || !seen.insert(Key(req.slot)).second)
            return RejectDisposition(Error::InvalidSlot);
        const Item* item = At(next, req.slot);
        if (!item) return RejectDisposition(Error::EmptySource);
        if (!ValidSnapshot(*item, req.expectedInstanceId,
                           req.expectedStackSize))
            return RejectDisposition(Error::SnapshotMismatch);
        if (req.amount == 0 || req.amount > item->quantity)
            return RejectDisposition(Error::InvalidAmount);
        if (Expired(*item, nowUnix))
            return RejectDisposition(Error::Expired);
        const Definition* def = catalog.Find(item->definitionId);
        if (!def) return RejectDisposition(Error::InvalidDefinition);
        RewardCredit reward;
        err = RewardFor(*item, *def, req.method, req.amount, reward);
        if (err != Error::None) return RejectDisposition(err);
        err = AddReward(plan.credits, reward);
        if (err != Error::None) return RejectDisposition(err);
        plan.removals.push_back(RemovalLine{item->instanceId,
            item->definitionId, req.amount, item->bound, req.method});

        Proposal step = Domain::Consume(next, catalog, req.slot, req.amount,
                                        next.revision, nowUnix);
        if (!step.Ok()) return RejectDisposition(step.error);
        next = std::move(step.candidate);
        // Internal steps do not expose a revision until entire batch works.
        next.revision = state.revision;
    }
    next.revision = state.revision + 1;
    // Refuse to publish a candidate with malformed equipment metadata or
    // a collision between bag/storage and the worn set.
    if (EquipmentDomain::Validate(next, equipped, catalog, equipment) !=
        EquipmentError::None)
        return RejectDisposition(Error::InvalidState);
    plan.changed = true;
    plan.candidate = std::move(next);
    return plan;
}

Proposal ItemLifecycle::ConsumeSlots(
        const State& state, const EquipmentState& equipped,
        const Catalog& catalog, const EquipmentCatalog& equipment,
        const std::vector<ConsumeSlotLine>& lines,
        std::uint64_t expectedRevision, std::int64_t nowUnix) {
    Error err = BeforeAction(state, catalog, expectedRevision);
    if (err != Error::None) return RejectConsume(err);
    if (EquipmentDomain::Validate(state, equipped, catalog, equipment) !=
        EquipmentError::None)
        return RejectConsume(Error::InvalidState);
    if (lines.empty() || lines.size() > MaxContainerSlots)
        return RejectConsume(Error::InvalidAmount);
    State next = state;
    std::set<std::pair<unsigned, std::size_t>> seen;
    for (const ConsumeSlotLine& req : lines) {
        // Equipment must go through explicit slot-specific logic.
        if (!ValidSlot(state, req.slot) ||
            req.slot.container != Container::Bag ||
            !seen.insert(Key(req.slot)).second)
            return RejectConsume(Error::InvalidSlot);
        const Item* item = At(next, req.slot);
        if (!item) return RejectConsume(Error::EmptySource);
        if (!ValidSnapshot(*item, req.expectedInstanceId,
                           req.expectedStackSize))
            return RejectConsume(Error::SnapshotMismatch);
        if (Expired(*item, nowUnix)) return RejectConsume(Error::Expired);
        const Definition* def = catalog.Find(item->definitionId);
        if (!def) return RejectConsume(Error::InvalidDefinition);
        if (def->kind == Kind::Equipment || item->equipment)
            return RejectConsume(Error::RequiresSubsystem);
        if (req.amount == 0 || req.amount > item->quantity)
            return RejectConsume(Error::InvalidAmount);
        Proposal step = Domain::Consume(next, catalog, req.slot, req.amount,
                                        next.revision, nowUnix);
        if (!step.Ok()) return RejectConsume(step.error);
        next = std::move(step.candidate);
        next.revision = state.revision;
    }
    next.revision = state.revision + 1;
    if (EquipmentDomain::Validate(next, equipped, catalog, equipment) !=
        EquipmentError::None)
        return RejectConsume(Error::InvalidState);
    return Proposal{Error::None, std::move(next), true};
}
} // namespace mistland::inventory
