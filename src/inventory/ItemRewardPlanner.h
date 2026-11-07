#pragma once
#include "inventory/ItemLifecycle.h"
#include "inventory/ItemUsePlanner.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace mistland::inventory {

struct EquipmentState;
class EquipmentCatalog;
class EquipmentRollCatalog;

// Original gift item binding: usually box-bound OR prize-bound;
// legacy is_box=SAME_AS_CONFIG overrides box binding.
enum class GiftBinding : std::uint8_t {
    InheritOrBound = 1, ExplicitPrizeBinding = 2
};
// Legacy gifts could apply fixed special attributes via GetFixSpecialAttr.
// Until those are audited, approval must explicitly choose the new MistLand
// unidentified-item flow. No implicit conversion of legacy special prizes.
enum class EquipmentGiftMode : std::uint8_t {
    Unapproved = 0, IssueUnidentified = 1
};
struct GiftPrize {
    std::uint32_t definitionId = 0;
    std::uint32_t quantity = 0;
    bool bound = false;
    GiftBinding binding = GiftBinding::InheritOrBound;
    std::int32_t professionRestriction = 0;
    std::uint64_t weight = 0; // RandomGift only; selection without replacement
    EquipmentGiftMode equipmentMode = EquipmentGiftMode::Unapproved;
};
struct GiftDefinition {
    std::uint32_t boxDefinitionId = 0;
    UseFamily family = UseFamily::None;
    std::vector<GiftPrize> prizes;
    std::uint32_t drawsPerOpening = 0; // RandomGift, without replacement
    std::uint64_t freePremiumCost = 0;  // Original m_need_gold
    std::uint64_t freePremiumReward = 0;// Original m_gold
    std::uint64_t boundPremiumReward = 0; // Original m_gold_bind
    std::uint64_t boundCoinReward = 0;  // Original m_coin_bind
};

// Specialized reward definitions, not a second inventory catalog.
// Only approved legacy definitions may be registered here.
class GiftCatalog final {
public:
    bool Register(GiftDefinition gift, const Catalog& items,
                  const EquipmentCatalog& equipment,
                  const EquipmentRollCatalog& rolls);
    const GiftDefinition* Find(std::uint32_t boxDefinitionId) const;
private:
    std::unordered_map<std::uint32_t, GiftDefinition> gifts_;
};

// Must be cryptographically seeded by the server before use. This interface
// must return a uniformly distributed value in [0,boundExclusive).
struct TrustedRandom {
    virtual ~TrustedRandom() = default;
    virtual std::uint64_t NextBelow(std::uint64_t boundExclusive) = 0;
};
// Caller has resolved actual currency holdings for the authenticated role.
struct TrustedEconomyView {
    std::uint64_t freePremiumAvailable = 0;
};
struct ResourceDebit {
    ResourceType resource = ResourceType::PremiumFree;
    std::uint64_t amount = 0;
};
struct RewardUsePlan {
    Error error = Error::InvalidState;
    State candidateInventory;
    UseTrackingState candidateTracking;
    ItemEffectIntent originalEffect;
    std::uint32_t rewardSourceGiftId = 0; // Origin for a future audit ledger.
    std::vector<Item> issuedItems;
    std::vector<RewardCredit> credits;
    std::vector<ResourceDebit> debits;
    bool changed = false;
    bool Ok() const { return error == Error::None; }
};

// Extends the *same* ItemUsePlanner and InventoryDomain. It never applies
// rewards, invokes a game object, changes currency or writes a database.
class ItemRewardPlanner final {
public:
    // selectionIndex: only SelectGift uses it. Other families ignore it.
    static RewardUsePlan Prepare(
        const State& inventory, const Catalog& items,
        const EquipmentState& equipped, const EquipmentCatalog& equipment,
        const EquipmentRollCatalog& rolls, const GiftCatalog& gifts,
        const UseTrackingState& tracking,
        Slot slot, const std::string& expectedInstanceId,
        std::uint32_t expectedStackQuantity, std::uint32_t requestQuantity,
        std::uint64_t expectedRevision, const CharacterUseFacts& facts,
        std::uint32_t selectionIndex, const ItemUseAuthority& authority,
        const TrustedEconomyView& economy, ItemIdAllocator& ids,
        TrustedRandom& random);
};
} // namespace mistland::inventory
