#pragma once
#include "inventory/EquipmentDomain.h"

#include <cstdint>
#include <string>
#include <vector>

namespace mistland::inventory {

// Values map to the original Knapsack::RecyclType numbers; never imply
// the right to recycle or the existence of a reward executor.
enum class RecycleType : std::uint16_t {
    None = 0, LingJing = 3, XiuWei = 5, MoJing = 6,
    MarriageExp = 8, ChuanShiFragment = 14
};
enum class ResourceType : std::uint16_t {
    BoundCoin = 1, LingJing = 2, XiuWei = 3,
    MoJing = 4, ChuanShiFragment = 5,
    Coin = 6, PremiumBound = 7, PremiumFree = 8, Experience = 9
};
enum class Disposition : std::uint8_t { Sell = 1, Recycle = 2 };

// Both item ID and stack size are mandatory to reject stale client intents.
// The request never decides the sale price or recycling reward.
struct DispositionLine {
    Slot slot;
    std::string expectedInstanceId;
    std::uint32_t expectedStackSize = 0;
    std::uint32_t amount = 0;
    Disposition method = Disposition::Sell;
};
struct RemovalLine {
    std::string instanceId;
    std::uint32_t definitionId = 0;
    std::uint32_t amount = 0;
    bool bound = false;
    Disposition method = Disposition::Sell;
};
struct RewardCredit {
    ResourceType resource = ResourceType::BoundCoin;
    std::uint64_t amount = 0;
};
// The inventory changes AND all credits must be committed together.
// This pure domain returns a PROPOSAL; it never pays players itself.
struct DispositionPlan {
    Error error = Error::InvalidState;
    State candidate;
    std::vector<RemovalLine> removals;
    std::vector<RewardCredit> credits;
    bool changed = false;
    bool Ok() const { return error == Error::None; }
};

struct ConsumeSlotLine {
    Slot slot;
    std::string expectedInstanceId;
    std::uint32_t expectedStackSize = 0;
    std::uint32_t amount = 0;
};

class ItemLifecycle final {
public:
    // Adapted from original Knapsack::CheckCanDiscard/DiscardSell/
    // DiscardRecycle*. Common equipment SELL uses the audited BASE price.
    // Equipment RECYCLE stays exclusive to EquipmentAdvancement;
    // never implement it with generic currency rewards.
    // No wallet, network or database mutation.
    static DispositionPlan PrepareDisposition(
        const State& state, const EquipmentState& equipped,
        const Catalog& catalog, const EquipmentCatalog& equipment,
        const std::vector<DispositionLine>& lines,
        std::uint64_t expectedRevision, std::int64_t nowUnix);

    // Port of ConsumeItemByIndexList: validates every slot first;
    // either every subtraction succeeds or nothing changes.
    // Equipment removal must be handled by the equipment module.
    static Proposal ConsumeSlots(
        const State& state, const EquipmentState& equipped,
        const Catalog& catalog, const EquipmentCatalog& equipment,
        const std::vector<ConsumeSlotLine>& lines,
        std::uint64_t expectedRevision, std::int64_t nowUnix);
};
} // namespace mistland::inventory
