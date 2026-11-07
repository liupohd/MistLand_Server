#pragma once
#include "inventory/InventoryDomain.h"
#include <cstdint>
#include <memory>
#include <string>
namespace mistland::inventory {
struct MySqlConnectionSettings {
    std::string host = "127.0.0.1";
    std::uint16_t port = 3306;
    std::string database, username, password;
};
enum class InventoryOperationKind : std::uint16_t {
    Move = 1, Split = 2, Grant = 3, Consume = 4
};
// Only Move and Split are eligible for the eventual player RPC path.
// In particular, a client must never call bare Consume (bypasses item use
// effects) or Grant (mints an item). Role/session validation is still required
// by the future network executor; this classification does not authenticate.
constexpr bool IsPlayerInventoryIntent(InventoryOperationKind kind) {
    return kind == InventoryOperationKind::Move ||
           kind == InventoryOperationKind::Split;
}
struct InventoryCommand {
    InventoryOperationKind kind = InventoryOperationKind::Move;
    std::string operationId; // 32-character lowercase hexadecimal
    std::uint64_t expectedRevision = 0;
    Slot source, destination;
    std::uint32_t quantity = 0;
    Item issuedItem; // Grant: trusted backend only
};
enum class PersistenceStatus : std::uint8_t {
    Applied, AlreadyApplied, Rejected, NotFound, DatabaseError
};
struct InventoryResult {
    PersistenceStatus status = PersistenceStatus::DatabaseError;
    Error domainError = Error::None;
    State state;
    std::string diagnostic; // Internal logs, not player-visible
    bool Succeeded() const {
        return status == PersistenceStatus::Applied ||
            status == PersistenceStatus::AlreadyApplied;
    }
};
// Caller must resolve role ID from a genuinely authenticated session.
// Each worker must own a distinct instance/DB connection.
class MySqlInventoryRepository final {
public:
    MySqlInventoryRepository();
    ~MySqlInventoryRepository();
    MySqlInventoryRepository(const MySqlInventoryRepository&) = delete;
    MySqlInventoryRepository& operator=(const MySqlInventoryRepository&) = delete;
    bool Open(const MySqlConnectionSettings&, std::string& error);
    void Close();
    InventoryResult Read(std::uint64_t trustedRoleId);
    // The trusted caller MUST resolve role ID from an authenticated
    // character session and, for storage, verify NPC/scene permission.
    // This path refuses grant/consume regardless of packet contents.
    InventoryResult ApplyPlayerIntent(std::uint64_t authenticatedRoleId,
                                      const InventoryCommand& command);
    // Backend-only: quest, loot, gifts, economy/item-use settlement.
    // Never publish this entry point to a client network handler.
    InventoryResult ApplyTrustedMutation(std::uint64_t trustedRoleId,
                                         const InventoryCommand& command);
private:
    InventoryResult ApplyInternal(std::uint64_t trustedRoleId,
                                  const InventoryCommand& command);
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace mistland::inventory
