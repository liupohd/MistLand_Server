#pragma once
#include "inventory/InventoryDomain.h"
#include <array>
#include <cstdint>
#include <string>
#include <unordered_map>

namespace mistland::inventory {

// Intentionally independent of UI, transport and storage. The actual character
// session, cooldowns and daily counters must come from the server authority.
struct UseTrackingState {
    std::uint32_t dayId = 0;
    std::unordered_map<std::uint32_t, std::uint32_t> usesTodayByDefinition;
    std::unordered_map<std::uint32_t, std::int64_t> cooldownUntilByGroup;
};
struct CharacterUseFacts {
    std::uint32_t level = 0;
    std::uint32_t dayId = 0;
    std::int64_t nowUnix = 0;
};

// The caller provides its trusted character restrictions and the set of
// actual effects already implemented server-side. Unknown effects fail closed.
struct ItemUseAuthority {
    virtual ~ItemUseAuthority() = default;
    virtual bool StatusAllowsUse(std::uint32_t definitionId) const = 0;
    virtual bool AllowsProfession(std::int32_t legacyRestriction) const = 0;
    virtual bool AllowsSex(std::int32_t legacyRestriction) const = 0;
    virtual bool HasEffectExecutor(UseFamily family,
                                   std::uint32_t legacyEffectId) const = 0;
};

struct ItemEffectIntent {
    std::uint32_t definitionId = 0;
    std::string instanceId;
    UseFamily family = UseFamily::None;
    std::uint32_t legacyEffectId = 0;
    std::array<std::int64_t, 5> legacyParams{};
    std::uint32_t actualQuantity = 0;
    bool bound = false;
};

// A plan NEVER executes its effect or changes the stored character state.
// Inventory, effects, cooldown and usage must be committed atomically later.
struct ItemUsePlan {
    Error error = Error::InvalidState;
    State candidateInventory;
    UseTrackingState candidateTracking;
    ItemEffectIntent effect;
    bool changed = false;
    bool Ok() const { return error == Error::None; }
};

class ItemUsePlanner final {
public:
    static ItemUsePlan Prepare(const State& inventory,
                               const Catalog& catalog,
                               const UseTrackingState& tracking,
                               Slot source, const std::string& expectedInstanceId,
                               std::uint32_t expectedStackQuantity,
                               std::uint32_t requestedQuantity,
                               std::uint64_t expectedRevision,
                               const CharacterUseFacts& facts,
                               const ItemUseAuthority& authority);
};
} // namespace mistland::inventory
