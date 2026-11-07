#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

// Server-owned inventory domain. No UI, packet layout or fake persistence.
namespace mistland::inventory {

constexpr std::uint32_t StateSchemaVersion = 1;
constexpr std::size_t MaxContainerSlots = 1024; // Input cap, NOT gameplay limit.
// Real legacy otherconfig.xml: bag_sortinorder_interval=2 seconds.
constexpr std::uint32_t LegacySortCooldownSeconds = 2;
constexpr std::size_t MaxItemAffixes = 16;

enum class Kind : std::uint8_t {
    Consumable = 1, Material = 2, Gift = 3, Equipment = 4, Other = 5
};

// Original NorexItem::Use and gift classes. These are legacy effect keys,
// NOT permissions to execute them without an installed server-side executor.
enum class UseFamily : std::uint8_t {
    None = 0, Norex = 1, FixedGift = 2, RandomGift = 3, SelectGift = 4
};
struct UsePolicy {
    UseFamily family = UseFamily::None;
    std::uint32_t legacyEffectId = 0;
    std::uint32_t minLevel = 0;
    std::int32_t professionRestriction = 0;
    std::int32_t sexRestriction = 0;
    std::uint32_t cooldownGroup = 0;
    std::uint32_t cooldownSeconds = 0;
    std::uint32_t dailyLimit = 0;
    bool allowMultiUse = false;
    std::array<std::int64_t, 5> legacyParams{};
};

struct Definition {
    std::uint32_t id = 0;
    Kind kind = Kind::Other;
    std::uint32_t maxStack = 1;
    bool allowStorage = true;
    bool allowSplit = false;
    // Legacy CanDiscard / CanSell / GetRecyclType rules.
    // Fail-closed until the source XML is audited and loaded.
    bool canDiscard = false;
    bool canSell = false;
    std::uint64_t sellPrice = 0;
    bool canRecycle = false;
    std::uint16_t recycleType = 0;
    std::uint64_t recycleValue = 0;
    UsePolicy use;
};

class Catalog final {
public:
    bool Register(Definition definition);
    const Definition* Find(std::uint32_t id) const;
private:
    std::unordered_map<std::uint32_t, Definition> definitions_;
};

struct AffixRoll {
    std::uint32_t typeId = 0;
    std::int32_t value = 0;
};

struct EquipmentData {
    std::uint16_t rarity = 0;
    bool identified = false;
    std::uint16_t upgradeLevel = 0;
    std::vector<AffixRoll> affixes;
};

struct Item {
    std::string instanceId;       // Server-allocated 128-bit hexadecimal ID.
    std::uint32_t definitionId = 0; // Catalog ID, not instance ID.
    std::uint32_t quantity = 0;
    bool bound = false;
    std::int64_t expiresAtUnix = 0; // Zero: never expires.
    std::uint64_t allocatedPrice = 0;
    std::optional<EquipmentData> equipment;
};

enum class Container : std::uint8_t { Bag = 1, Storage = 2 };
struct Slot {
    Container container = Container::Bag;
    std::size_t index = 0;
};

struct State {
    std::uint32_t schemaVersion = StateSchemaVersion;
    std::uint64_t revision = 0;
    std::size_t unlockedBagSlots = 0;
    std::size_t unlockedStorageSlots = 0;
    bool locked = false;
    std::vector<std::optional<Item>> bag;
    std::vector<std::optional<Item>> storage;
};

enum class Error : std::uint8_t {
    None, SchemaMismatch, InvalidState, InvalidDefinition, InvalidItem,
    DuplicateInstance, Locked, RevisionConflict, InvalidSlot, EmptySource,
    NoSpace, InvalidAmount, NotSplittable, Expired, StorageDenied,
    RevisionExhausted,
    ActionDenied, RequiresSubsystem, RewardOverflow, SnapshotMismatch,
    EligibilityDenied, DailyLimitReached, CooldownActive
};

// This is a PROPOSED next state. A persistence layer must commit the
// candidate using compare-and-swap on expectedRevision before publishing it.
struct Proposal {
    Error error = Error::InvalidState;
    State candidate;
    bool changed = false;
    bool Ok() const { return error == Error::None; }
};

struct ItemIdAllocator {
    virtual ~ItemIdAllocator() = default;
    virtual std::string NextInstanceId() = 0;
};

class Domain final {
public:
    static Error Validate(const State& state, const Catalog& catalog);
    // Player intents: caller MUST verify authenticated ownership.
    static Proposal Move(const State& state, const Catalog& catalog,
                         Slot from, Slot to, std::uint64_t expectedRevision,
                         std::int64_t nowUnix);
    static Proposal Split(const State& state, const Catalog& catalog,
                          Slot source, std::uint32_t amount,
                          std::uint64_t expectedRevision, std::int64_t nowUnix,
                          ItemIdAllocator& ids);
    // Explicit quantity transfer from bag/storage to an exact destination.
    // The source keeps its instance identity. When splitting into an empty
    // slot, the new stack receives a NEW server-generated instance identity.
    // A full-stack drag must use Move; there is no implicit partial swap.
    // Source and destination snapshots prevent stale UI actions.
    static Proposal TransferAmount(
        const State& state, const Catalog& catalog, Slot from, Slot to,
        std::uint32_t amount, const std::string& expectedSourceInstanceId,
        std::uint32_t expectedSourceQuantity,
        const std::optional<std::string>& expectedDestinationInstanceId,
        std::uint64_t expectedRevision, std::int64_t nowUnix,
        ItemIdAllocator& ids);

    // Server-only intents: NEVER expose directly as client requests.
    static Proposal Grant(const State& state, const Catalog& catalog,
                          const Item& issuedItem, std::uint64_t expectedRevision,
                          std::int64_t nowUnix);
    static Proposal Consume(const State& state, const Catalog& catalog,
                            Slot source, std::uint32_t amount,
                            std::uint64_t expectedRevision, std::int64_t nowUnix);
    // Atomic batch operations ported from the original Knapsack.
    // Each successful mutating call increases revision once.
    // Trusted now/last timestamps come from the authenticated executor,
    // not the client. Persist/update last accepted sort even for no-ops.
    static Proposal Sort(const State& state, const Catalog& catalog,
                         Container container, std::uint64_t expectedRevision,
                         std::int64_t nowUnix, std::int64_t lastSortAtUnix,
                         std::uint32_t cooldownSeconds);
    static Proposal GrantBatch(const State& state, const Catalog& catalog,
                               const std::vector<Item>& items,
                               std::uint64_t expectedRevision,
                               std::int64_t nowUnix);
    // Server-only: consumes multiple bag stacks, bound items first.
    static Proposal ConsumeByDefinition(const State& state, const Catalog& catalog,
                                        std::uint32_t definitionId,
                                        std::uint64_t amount,
                                        std::uint64_t expectedRevision,
                                        std::int64_t nowUnix);
    // Requires permission to access the actual world storage.
    static Proposal TakeAllFromStorage(const State& state, const Catalog& catalog,
                                       std::uint64_t expectedRevision,
                                       std::int64_t nowUnix);
    // Only the authenticated inventory owner/service may run expiry cleanup.
    // It returns removal evidence with the candidate for a future one-shot,
    // revision-checked persistence transaction.
    struct ExpiredRemoval {
        std::string instanceId;
        std::uint32_t definitionId = 0;
        std::uint32_t quantity = 0;
        bool bound = false;
        std::int64_t expiresAtUnix = 0;
        std::uint64_t allocatedPrice = 0;
    };
    struct CleanupResult {
        Error error = Error::InvalidState;
        State candidate;
        std::vector<ExpiredRemoval> removed;
        bool changed = false;
        bool Ok() const { return error == Error::None; }
    };
    static CleanupResult PurgeExpired(const State& state,
                                      const Catalog& catalog,
                                      std::uint64_t expectedRevision,
                                      std::int64_t nowUnix);

    static std::optional<std::uint64_t> Count(const State& state,
                                              const Catalog& catalog,
                                              Container container,
                                              std::uint32_t definitionId,
                                              std::int64_t nowUnix);
};
} // namespace mistland::inventory
