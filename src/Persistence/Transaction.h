#pragma once

#include "Core/Result.h"

namespace equilorien::persistence {

class Connection;

enum class TransactionMode {
    Deferred,
    Immediate, // takes the write lock up front; preferred for read-modify-write
    Exclusive
};

// RAII transaction. Rolls back on destruction unless committed.
class Transaction {
public:
    Transaction() = default;
    ~Transaction();

    Transaction(const Transaction&) = delete;
    Transaction& operator=(const Transaction&) = delete;
    Transaction(Transaction&& other) noexcept;
    Transaction& operator=(Transaction&& other) noexcept;

    static core::Result<Transaction> begin(Connection& connection, TransactionMode mode = TransactionMode::Immediate);

    [[nodiscard]] bool isActive() const noexcept { return connection_ != nullptr; }

    core::Status commit();
    core::Status rollback();

private:
    explicit Transaction(Connection& connection) : connection_(&connection) {}
    void release() noexcept { connection_ = nullptr; }

    Connection* connection_{nullptr};
};

} // namespace equilorien::persistence
