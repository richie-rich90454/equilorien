#include "Persistence/Transaction.h"

#include "Persistence/Connection.h"

#include <utility>

namespace equilorien::persistence {

Transaction::~Transaction()
{
    if (connection_ != nullptr) {
        (void)connection_->execute("ROLLBACK");
    }
}

Transaction::Transaction(Transaction&& other) noexcept
    : connection_(std::exchange(other.connection_, nullptr))
{
}

Transaction& Transaction::operator=(Transaction&& other) noexcept
{
    if (this != &other) {
        if (connection_ != nullptr) {
            (void)connection_->execute("ROLLBACK");
        }
        connection_ = std::exchange(other.connection_, nullptr);
    }
    return *this;
}

core::Result<Transaction> Transaction::begin(Connection& connection, TransactionMode mode)
{
    const char* sql = "BEGIN";
    switch (mode) {
    case TransactionMode::Deferred: sql = "BEGIN DEFERRED"; break;
    case TransactionMode::Immediate: sql = "BEGIN IMMEDIATE"; break;
    case TransactionMode::Exclusive: sql = "BEGIN EXCLUSIVE"; break;
    }
    if (core::Status status = connection.execute(sql); !status) {
        return status.error();
    }
    return Transaction(connection);
}

core::Status Transaction::commit()
{
    if (connection_ == nullptr) {
        return core::makeError(core::ErrorCode::InvalidArgument, "transaction is not active", "commit");
    }
    core::Status status = connection_->execute("COMMIT");
    if (status) {
        release();
    }
    return status;
}

core::Status Transaction::rollback()
{
    if (connection_ == nullptr) {
        return core::makeError(core::ErrorCode::InvalidArgument, "transaction is not active", "rollback");
    }
    core::Status status = connection_->execute("ROLLBACK");
    release();
    return status;
}

} // namespace equilorien::persistence
