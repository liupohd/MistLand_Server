#include "inventory/MySqlInventoryRepository.h"
#include <mysql.h>
#include <algorithm>
#include <charconv>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace mistland::inventory {
namespace {
using Database = std::unique_ptr<MYSQL, decltype(&mysql_close)>;
using Rows = std::unique_ptr<MYSQL_RES, decltype(&mysql_free_result)>;

bool HexId(const std::string& s) {
    return s.size() == 32 && s != std::string(32, '0') &&
        std::all_of(s.begin(), s.end(), [](unsigned char c) {
            return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
        });
}
void Sql(MYSQL* db, const std::string& q) {
    if (mysql_real_query(db, q.c_str(), static_cast<unsigned long>(q.size())))
        throw std::runtime_error(mysql_error(db));
}
Rows Select(MYSQL* db, const std::string& q) {
    Sql(db, q);
    auto* result = mysql_store_result(db);
    if (!result) throw std::runtime_error(mysql_error(db));
    return Rows(result, mysql_free_result);
}
template<typename T> T Number(const char* str) {
    if (!str) throw std::runtime_error("SQL inventory field is NULL");
    T n{};
    const char* end = str + std::char_traits<char>::length(str);
    auto p = std::from_chars(str, end, n);
    if (p.ec != std::errc{} || p.ptr != end)
        throw std::runtime_error("Invalid SQL inventory number");
    return n;
}
std::string ReadId(const char* str) {
    if (!str) throw std::runtime_error("Inventory item id is NULL");
    std::string id(str);
    if (!HexId(id)) throw std::runtime_error("Invalid persistent item id");
    return id;
}
Catalog LoadCatalog(MYSQL* db) {
    Catalog catalog;
    auto rows = Select(db, "SELECT definition_id,item_kind,max_stack,"
                           "allow_storage,allow_split FROM mistland_item_definition");
    MYSQL_ROW r;
    while ((r = mysql_fetch_row(rows.get())) != nullptr) {
        Definition d;
        d.id = Number<std::uint32_t>(r[0]);
        d.kind = static_cast<Kind>(Number<std::uint8_t>(r[1]));
        d.maxStack = Number<std::uint32_t>(r[2]);
        auto storage = Number<std::uint8_t>(r[3]);
        auto split = Number<std::uint8_t>(r[4]);
        if (storage > 1 || split > 1)
            throw std::runtime_error("Invalid item catalog flags");
        d.allowStorage = storage == 1;
        d.allowSplit = split == 1;
        if (!catalog.Register(d))
            throw std::runtime_error("Invalid or duplicate catalog definition");
    }
    return catalog;
}
bool LoadState(MYSQL* db, std::uint64_t roleId,
               const Catalog& catalog, State& state) {
    const auto ownerId = std::to_string(roleId); // typed numeric, not packet text
    auto owner = Select(db, "SELECT schema_version,revision,bag_capacity,"
        "bag_unlocked,storage_capacity,storage_unlocked,is_locked "
        "FROM mistland_inventory_owner WHERE role_id=" + ownerId + " FOR UPDATE");
    MYSQL_ROW r = mysql_fetch_row(owner.get());
    if (!r) return false;
    state.schemaVersion = Number<std::uint32_t>(r[0]);
    state.revision = Number<std::uint64_t>(r[1]);
    std::size_t bag = Number<std::size_t>(r[2]);
    state.unlockedBagSlots = Number<std::size_t>(r[3]);
    std::size_t storage = Number<std::size_t>(r[4]);
    state.unlockedStorageSlots = Number<std::size_t>(r[5]);
    auto isLocked = Number<std::uint8_t>(r[6]);
    if (isLocked > 1 || bag > MaxContainerSlots ||
        storage > MaxContainerSlots ||
        state.unlockedBagSlots > bag ||
        state.unlockedStorageSlots > storage)
        throw std::runtime_error("Invalid inventory capacities");
    state.locked = isLocked != 0;
    state.bag.resize(bag);
    state.storage.resize(storage);
    auto items = Select(db, "SELECT i.instance_id,i.container_type,"
        "i.slot_index,i.definition_id,i.quantity,i.is_bound,"
        "i.expires_at_unix,i.allocated_price,e.rarity,e.is_identified,"
        "e.upgrade_level FROM mistland_item_instance i LEFT JOIN "
        "mistland_equipment_instance e ON e.instance_id=i.instance_id "
        "WHERE i.role_id=" + ownerId);
    while ((r = mysql_fetch_row(items.get())) != nullptr) {
        Item item;
        item.instanceId = ReadId(r[0]);
        const auto location = Number<std::uint8_t>(r[1]);
        const auto index = Number<std::size_t>(r[2]);
        item.definitionId = Number<std::uint32_t>(r[3]);
        item.quantity = Number<std::uint32_t>(r[4]);
        auto bound = Number<std::uint8_t>(r[5]);
        if (bound > 1) throw std::runtime_error("Invalid bound flag");
        item.bound = bound != 0;
        item.expiresAtUnix = Number<std::int64_t>(r[6]);
        item.allocatedPrice = Number<std::uint64_t>(r[7]);
        if (r[8]) {
            EquipmentData eq;
            eq.rarity = Number<std::uint16_t>(r[8]);
            auto identified = Number<std::uint8_t>(r[9]);
            if (identified > 1)
                throw std::runtime_error("Invalid identification flag");
            eq.identified = identified != 0;
            eq.upgradeLevel = Number<std::uint16_t>(r[10]);
            item.equipment = std::move(eq);
        }
        auto* slots = location == 1 ? &state.bag :
                      location == 2 ? &state.storage : nullptr;
        if (!slots || index >= slots->size() || (*slots)[index])
            throw std::runtime_error("Invalid or occupied inventory slot");
        (*slots)[index] = std::move(item);
    }
    auto affixes = Select(db, "SELECT a.instance_id,a.affix_index,"
        "a.affix_type_id,a.affix_value FROM mistland_equipment_affix a "
        "JOIN mistland_item_instance i ON a.instance_id=i.instance_id "
        "WHERE i.role_id=" + ownerId + " ORDER BY a.instance_id,a.affix_index");
    while ((r = mysql_fetch_row(affixes.get())) != nullptr) {
        const auto id = ReadId(r[0]);
        const auto index = Number<std::uint8_t>(r[1]);
        const AffixRoll roll{Number<std::uint32_t>(r[2]),
                             Number<std::int32_t>(r[3])};
        bool located = false;
        for (auto* slots : {&state.bag, &state.storage}) {
            for (auto& item : *slots) {
                if (item && item->instanceId == id) {
                    if (!item->equipment ||
                        index >= MaxItemAffixes ||
                        index != item->equipment->affixes.size())
                        throw std::runtime_error("Invalid equipment affix index");
                    item->equipment->affixes.push_back(roll);
                    located = true;
                    break;
                }
            }
            if (located) break;
        }
        if (!located) throw std::runtime_error("Orphaned affix");
    }
    if (Domain::Validate(state, catalog) != Error::None)
        throw std::runtime_error("Persisted inventory fails domain validation");
    return true;
}
std::string Fingerprint(const InventoryCommand& c) {
    // ASCII decimal integers and validated hex only. No free text is used
    // anywhere in the dynamically formed SQL below.
    std::string s = "inventory-v1|" +
        std::to_string(static_cast<unsigned>(c.kind)) + "|" +
        std::to_string(c.expectedRevision) + "|" +
        std::to_string(static_cast<unsigned>(c.source.container)) + "|" +
        std::to_string(c.source.index) + "|" +
        std::to_string(static_cast<unsigned>(c.destination.container)) + "|" +
        std::to_string(c.destination.index) + "|" +
        std::to_string(c.quantity);
    if (c.kind == InventoryOperationKind::Grant) {
        const Item& item = c.issuedItem;
        s += "|" + item.instanceId + "|" + std::to_string(item.definitionId) +
             "|" + std::to_string(item.quantity) + "|" +
             std::to_string(item.bound) + "|" +
             std::to_string(item.expiresAtUnix) + "|" +
             std::to_string(item.allocatedPrice);
        if (item.equipment) {
            const auto& eq = *item.equipment;
            s += "|1|" + std::to_string(eq.rarity) + "|" +
                 std::to_string(eq.identified) + "|" +
                 std::to_string(eq.upgradeLevel) + "|" +
                 std::to_string(eq.affixes.size());
            for (const auto& a : eq.affixes)
                s += "|" + std::to_string(a.typeId) +
                     "|" + std::to_string(a.value);
        } else {
            s += "|0";
        }
    }
    return s;
}
class DbAllocator final : public ItemIdAllocator {
public:
    explicit DbAllocator(MYSQL* db) : db_(db) {}
    std::string NextInstanceId() override {
        auto result = Select(db_, "SELECT LOWER(REPLACE(UUID(),'-',''))");
        MYSQL_ROW r = mysql_fetch_row(result.get());
        if (!r) throw std::runtime_error("Database UUID unavailable");
        return ReadId(r[0]);
    }
private:
    MYSQL* db_;
};
void SaveState(MYSQL* db, std::uint64_t roleId,
               const State& before, const State& next) {
    const auto role = std::to_string(roleId);
    // Park all existing indices 1024..2047 temporarily. This guarantees a
    // swap does not collide with the UNIQUE(role,container,slot) constraint.
    // The item ID is never destroyed simply because its slot changed.
    Sql(db, "UPDATE mistland_item_instance SET slot_index=slot_index+" +
        std::to_string(MaxContainerSlots) + " WHERE role_id=" + role);
    std::unordered_set<std::string> oldIds, newIds;
    for (const auto* slots : {&before.bag, &before.storage})
        for (const auto& entry : *slots)
            if (entry) oldIds.insert(entry->instanceId);
    for (const auto* slots : {&next.bag, &next.storage})
        for (const auto& entry : *slots)
            if (entry) newIds.insert(entry->instanceId);
    for (const auto& id : oldIds)
        if (!newIds.count(id))
            Sql(db, "DELETE FROM mistland_item_instance WHERE role_id=" +
                role + " AND instance_id='" + id + "'");
    auto write = [&](const std::vector<std::optional<Item>>& slots,
                     unsigned container) {
        for (std::size_t index = 0; index < slots.size(); ++index) {
            if (!slots[index]) continue;
            const Item& item = *slots[index];
            if (!HexId(item.instanceId))
                throw std::runtime_error("Invalid item ID on write");
            if (oldIds.count(item.instanceId)) {
                Sql(db, "UPDATE mistland_item_instance SET container_type=" +
                    std::to_string(container) + ",slot_index=" +
                    std::to_string(index) + ",definition_id=" +
                    std::to_string(item.definitionId) + ",quantity=" +
                    std::to_string(item.quantity) + ",is_bound=" +
                    std::to_string(item.bound ? 1 : 0) + ",expires_at_unix=" +
                    std::to_string(item.expiresAtUnix) + ",allocated_price=" +
                    std::to_string(item.allocatedPrice) + " WHERE role_id=" +
                    role + " AND instance_id='" + item.instanceId + "'");
                if (mysql_affected_rows(db) != 1)
                    throw std::runtime_error("Item missing during state update");
                continue;
            }
            Sql(db, "INSERT INTO mistland_item_instance (instance_id,role_id,"
                "container_type,slot_index,definition_id,quantity,is_bound,"
                "expires_at_unix,allocated_price) VALUES ('" + item.instanceId +
                "'," + role + "," + std::to_string(container) + "," +
                std::to_string(index) + "," +
                std::to_string(item.definitionId) + "," +
                std::to_string(item.quantity) + "," +
                std::to_string(item.bound ? 1 : 0) + "," +
                std::to_string(item.expiresAtUnix) + "," +
                std::to_string(item.allocatedPrice) + ")");
            if (!item.equipment) continue;
            const auto& eq = *item.equipment;
            Sql(db, "INSERT INTO mistland_equipment_instance (instance_id,"
                "rarity,is_identified,upgrade_level) VALUES ('" +
                item.instanceId + "'," + std::to_string(eq.rarity) + "," +
                std::to_string(eq.identified ? 1 : 0) + "," +
                std::to_string(eq.upgradeLevel) + ")");
            for (std::size_t n = 0; n < eq.affixes.size(); ++n)
                Sql(db, "INSERT INTO mistland_equipment_affix "
                    "(instance_id,affix_index,affix_type_id,affix_value) "
                    "VALUES ('" + item.instanceId + "'," + std::to_string(n) +
                    "," + std::to_string(eq.affixes[n].typeId) + "," +
                    std::to_string(eq.affixes[n].value) + ")");
        }
    };
    write(next.bag, 1);
    write(next.storage, 2);
    // Capacity and unlocked counts belong to the SAME atomic inventory
    // aggregate. Persist them with the revision so expansion survives reload.
    // Updating revision alone would silently revert unlocked slots on login.
    Sql(db, "UPDATE mistland_inventory_owner SET revision=" +
        std::to_string(next.revision) + ",bag_capacity=" +
        std::to_string(next.bag.size()) + ",bag_unlocked=" +
        std::to_string(next.unlockedBagSlots) + ",storage_capacity=" +
        std::to_string(next.storage.size()) + ",storage_unlocked=" +
        std::to_string(next.unlockedStorageSlots) + ",is_locked=" +
        std::to_string(next.locked ? 1 : 0) + " WHERE role_id=" + role +
        " AND revision=" + std::to_string(before.revision));
    if (mysql_affected_rows(db) != 1)
        throw std::runtime_error("Inventory revision changed during save");
}
class Transaction final {
public:
    explicit Transaction(MYSQL* db) : db_(db) {
        Sql(db_, "START TRANSACTION");
    }
    ~Transaction() { if (!committed_) mysql_rollback(db_); }
    void Commit() {
        if (mysql_commit(db_)) throw std::runtime_error(mysql_error(db_));
        committed_ = true;
    }
private:
    MYSQL* db_;
    bool committed_ = false;
};
InventoryResult Failure(PersistenceStatus status, std::string why) {
    InventoryResult r;
    r.status = status;
    r.diagnostic = std::move(why);
    return r;
}
} // namespace

struct MySqlInventoryRepository::Impl {
    Database db{nullptr, mysql_close};
};
MySqlInventoryRepository::MySqlInventoryRepository()
    : impl_(std::make_unique<Impl>()) {}
MySqlInventoryRepository::~MySqlInventoryRepository() = default;
void MySqlInventoryRepository::Close() {
    if (impl_) impl_->db.reset();
}
bool MySqlInventoryRepository::Open(const MySqlConnectionSettings& settings,
                                    std::string& error) {
    Close();
    if (settings.database.empty() || settings.username.empty() ||
        settings.port == 0) {
        error = "MariaDB connection parameters missing";
        return false;
    }
    impl_->db.reset(mysql_init(nullptr));
    if (!impl_->db) {
        error = "MariaDB allocation failed";
        return false;
    }
    auto* db = impl_->db.get();
    bool reconnect = false; // No hidden retry after uncertain commit.
    mysql_options(db, MYSQL_OPT_RECONNECT, &reconnect);
    unsigned timeout = 5;
    mysql_options(db, MYSQL_OPT_CONNECT_TIMEOUT, &timeout);
    mysql_options(db, MYSQL_OPT_READ_TIMEOUT, &timeout);
    mysql_options(db, MYSQL_OPT_WRITE_TIMEOUT, &timeout);
    if (!mysql_real_connect(db, settings.host.c_str(),
                            settings.username.c_str(),
                            settings.password.c_str(),
                            settings.database.c_str(),
                            settings.port, nullptr, 0)) {
        error = mysql_error(db);
        Close();
        return false;
    }
    if (mysql_set_character_set(db, "utf8mb4")) {
        error = mysql_error(db);
        Close();
        return false;
    }
    try {
        Select(db, "SELECT COUNT(*) FROM mistland_item_definition");
    } catch (const std::exception& e) {
        error = e.what();
        Close();
        return false;
    }
    return true;
}
InventoryResult MySqlInventoryRepository::Read(std::uint64_t roleId) {
    if (!roleId) return Failure(PersistenceStatus::Rejected, "Untrusted role");
    auto* db = impl_->db.get();
    if (!db) return Failure(PersistenceStatus::DatabaseError, "Not connected");
    try {
        Transaction tx(db);
        Catalog catalog = LoadCatalog(db);
        State state;
        if (!LoadState(db, roleId, catalog, state))
            return Failure(PersistenceStatus::NotFound, "Inventory owner missing");
        tx.Commit();
        InventoryResult result;
        result.status = PersistenceStatus::Applied;
        result.state = std::move(state);
        return result;
    } catch (const std::exception& e) {
        return Failure(PersistenceStatus::DatabaseError, e.what());
    }
}
InventoryResult MySqlInventoryRepository::ApplyPlayerIntent(
        std::uint64_t authenticatedRoleId, const InventoryCommand& command) {
    if (!IsPlayerInventoryIntent(command.kind))
        return Failure(PersistenceStatus::Rejected,
                       "Operation is not a player inventory intent");
    return ApplyInternal(authenticatedRoleId, command);
}

InventoryResult MySqlInventoryRepository::ApplyTrustedMutation(
        std::uint64_t trustedRoleId, const InventoryCommand& command) {
    return ApplyInternal(trustedRoleId, command);
}

InventoryResult MySqlInventoryRepository::ApplyInternal(
        std::uint64_t roleId, const InventoryCommand& command) {
    if (!roleId || !HexId(command.operationId) ||
        (command.kind != InventoryOperationKind::Move &&
         command.kind != InventoryOperationKind::Split &&
         command.kind != InventoryOperationKind::Grant &&
         command.kind != InventoryOperationKind::Consume) ||
        (command.kind == InventoryOperationKind::Grant &&
         !HexId(command.issuedItem.instanceId)))
        return Failure(PersistenceStatus::Rejected, "Invalid inventory command");
    auto* db = impl_->db.get();
    if (!db) return Failure(PersistenceStatus::DatabaseError, "Not connected");
    try {
        Transaction tx(db);
        Catalog catalog = LoadCatalog(db);
        State state;
        if (!LoadState(db, roleId, catalog, state))
            return Failure(PersistenceStatus::NotFound, "Inventory owner missing");
        // sha256 request ledger: safe encoding contains only numbers and
        // validated lowercase hex; operation ID cannot contain SQL characters.
        const std::string encoded = Fingerprint(command);
        const std::string role = std::to_string(roleId);
        auto previous = Select(db, "SELECT operation_kind,"
            "(request_sha256=UNHEX(SHA2('" + encoded + "',256))) "
            "FROM mistland_inventory_operation WHERE role_id=" + role +
            " AND operation_id='" + command.operationId + "'");
        MYSQL_ROW prior = mysql_fetch_row(previous.get());
        if (prior) {
            if (Number<std::uint16_t>(prior[0]) !=
                    static_cast<std::uint16_t>(command.kind) ||
                Number<std::uint8_t>(prior[1]) != 1)
                return Failure(PersistenceStatus::Rejected,
                               "Operation ID reused with other parameters");
            tx.Commit();
            InventoryResult r;
            r.status = PersistenceStatus::AlreadyApplied;
            r.state = std::move(state);
            return r;
        }
        auto clock = Select(db, "SELECT UNIX_TIMESTAMP()");
        MYSQL_ROW current = mysql_fetch_row(clock.get());
        if (!current) throw std::runtime_error("Database clock unavailable");
        const auto nowUnix = Number<std::int64_t>(current[0]);
        DbAllocator allocator(db);
        Proposal p;
        switch (command.kind) {
            case InventoryOperationKind::Move:
                p = Domain::Move(state, catalog, command.source,
                                 command.destination,
                                 command.expectedRevision, nowUnix);
                break;
            case InventoryOperationKind::Split:
                p = Domain::Split(state, catalog, command.source,
                                  command.quantity, command.expectedRevision,
                                  nowUnix, allocator);
                break;
            case InventoryOperationKind::Grant:
                p = Domain::Grant(state, catalog, command.issuedItem,
                                  command.expectedRevision, nowUnix);
                break;
            case InventoryOperationKind::Consume:
                p = Domain::Consume(state, catalog, command.source,
                                    command.quantity, command.expectedRevision,
                                    nowUnix);
                break;
        }
        if (!p.Ok()) {
            InventoryResult r;
            r.status = PersistenceStatus::Rejected;
            r.domainError = p.error;
            return r;
        }
        if (p.changed) SaveState(db, roleId, state, p.candidate);
        Sql(db, "INSERT INTO mistland_inventory_operation (role_id,"
            "operation_id,operation_kind,request_sha256,revision_before,"
            "revision_after) VALUES (" + role + ",'" + command.operationId +
            "'," + std::to_string(static_cast<unsigned>(command.kind)) +
            ",UNHEX(SHA2('" + encoded + "',256))," +
            std::to_string(state.revision) + "," +
            std::to_string(p.candidate.revision) + ")");
        tx.Commit();
        InventoryResult result;
        result.status = PersistenceStatus::Applied;
        result.state = std::move(p.candidate);
        return result;
    } catch (const std::exception& e) {
        return Failure(PersistenceStatus::DatabaseError, e.what());
    }
}
} // namespace mistland::inventory
