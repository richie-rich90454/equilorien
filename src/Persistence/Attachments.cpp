#include "Persistence/Attachments.h"

#include "Core/Uuid.h"
#include "Persistence/Database.h"
#include "Persistence/Internal.h"
#include "Persistence/Statement.h"
#include "Persistence/Transaction.h"

#include <algorithm>
#include <fstream>
#include <string_view>
#include <system_error>
#include <utility>

namespace equilorien::persistence {

namespace fs = std::filesystem;

namespace {

using detail::fromEpochSeconds;
using detail::now;
using detail::pathFromUtf8;
using detail::pathToUtf8;
using detail::toEpochSeconds;

constexpr const char* kAttachmentColumns =
    "id, responsibility_id, file_name, mime_type, size_bytes, storage_path, checksum, created_at, "
    "deleted_at, content_kind, embedded_content, updated_at, revision";

AttachmentRecord readAttachment(const Statement& statement)
{
    AttachmentRecord record;
    record.id = statement.columnText(0);
    record.responsibilityId = statement.columnText(1);
    record.fileName = statement.columnText(2);
    record.mimeType = statement.columnText(3);
    record.sizeBytes = statement.columnInt64(4);
    record.storagePath = statement.columnText(5);
    record.checksum = statement.columnText(6);
    record.createdAt = fromEpochSeconds(statement.columnInt64(7));
    if (!statement.columnIsNull(8)) {
        record.deletedAt = fromEpochSeconds(statement.columnInt64(8));
    }
    record.contentKind = statement.columnText(9);
    if (!statement.columnIsNull(10)) {
        record.embeddedContent = statement.columnBlob(10);
    }
    if (!statement.columnIsNull(11)) {
        record.updatedAt = fromEpochSeconds(statement.columnInt64(11));
    }
    record.revision = statement.columnInt64(12);
    return record;
}

core::Status validateRecord(const AttachmentRecord& record)
{
    if (!core::isUuid(record.id)) {
        return core::makeError(core::ErrorCode::InvalidArgument, "identifier is not a UUID",
                               "responsibility_attachments");
    }
    if (record.responsibilityId.empty()) {
        return core::makeError(core::ErrorCode::Validation, "attachment needs a responsibility",
                               "responsibility_attachments");
    }
    if (record.fileName.empty()) {
        return core::makeError(core::ErrorCode::Validation, "attachment needs a file name",
                               "responsibility_attachments");
    }
    if (record.contentKind != "external" && record.contentKind != "embedded") {
        return core::makeError(core::ErrorCode::Validation,
                               "attachment content kind must be 'external' or 'embedded'",
                               "responsibility_attachments");
    }
    if (record.contentKind == "external" && record.storagePath.empty()) {
        return core::makeError(core::ErrorCode::Validation, "external attachment needs a storage path",
                               "responsibility_attachments");
    }
    return core::Status{};
}

bool isInside(const fs::path& candidate, const fs::path& directory)
{
    std::error_code ec;
    const fs::path absoluteCandidate = fs::absolute(candidate, ec).lexically_normal();
    if (ec) {
        return false;
    }
    const fs::path absoluteDirectory = fs::absolute(directory, ec).lexically_normal();
    if (ec) {
        return false;
    }
    const fs::path relative = absoluteCandidate.lexically_relative(absoluteDirectory);
    if (relative.empty()) {
        return false; // different roots (e.g. another drive)
    }
    return *relative.begin() != "..";
}

std::string jsonEscape(std::string_view text)
{
    std::string out;
    out.reserve(text.size() + 8);
    for (const char c : text) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (static_cast<unsigned char>(c) < 0x20) {
                out += '?';
            } else {
                out += c;
            }
        }
    }
    return out;
}

} // namespace

bool isRelativeAttachmentReference(const std::string& reference)
{
    if (reference.empty()) {
        return false;
    }
    return !pathFromUtf8(reference).is_absolute();
}

fs::path resolveAttachmentPath(const fs::path& databasePath, const std::string& reference)
{
    const fs::path stored = pathFromUtf8(reference);
    if (stored.is_absolute() || reference.empty()) {
        return stored.lexically_normal();
    }
    return (databasePath.parent_path() / stored).lexically_normal();
}

std::string makeAttachmentReference(const fs::path& databasePath, const fs::path& filePath)
{
    std::error_code ec;
    const fs::path directory = fs::absolute(databasePath.parent_path(), ec).lexically_normal();
    const fs::path absoluteFile = fs::absolute(filePath, ec).lexically_normal();
    if (ec) {
        return pathToUtf8(filePath);
    }
    const fs::path relative = absoluteFile.lexically_relative(directory);
    if (relative.empty() || *relative.begin() == "..") {
        return pathToUtf8(absoluteFile);
    }
    return pathToUtf8(relative);
}

// ---------------------------------------------------------------------------
// AttachmentRepository
// ---------------------------------------------------------------------------
core::Result<AttachmentRecord> AttachmentRepository::insert(AttachmentRecord record)
{
    if (record.id.empty()) {
        record.id = core::generateUuidV4();
    }
    if (record.contentKind == "embedded" && record.storagePath.empty()) {
        record.storagePath = "embedded:" + record.id;
    }
    if (core::Status valid = validateRecord(record); !valid) {
        return valid.error();
    }
    if (record.sizeBytes < 0) {
        return core::makeError(core::ErrorCode::Validation, "attachment size must not be negative",
                               "responsibility_attachments");
    }
    if (record.contentKind == "embedded" && record.sizeBytes == 0 && record.embeddedContent) {
        record.sizeBytes = static_cast<std::int64_t>(record.embeddedContent->size());
    }
    record.createdAt = record.createdAt.time_since_epoch().count() == 0 ? now() : record.createdAt;
    record.updatedAt = now();
    record.revision = 1;

    auto statement = connection_->prepare(
        "INSERT INTO responsibility_attachments(id, responsibility_id, file_name, mime_type, size_bytes, "
        "storage_path, checksum, created_at, deleted_at, content_kind, embedded_content, updated_at, revision) "
        "VALUES(?, ?, ?, ?, ?, ?, ?, ?, NULL, ?, ?, ?, 1)");
    if (!statement) {
        return statement.error();
    }
    Statement& sql = statement.value();
    if (core::Status bound = sql.bind(1, record.id); !bound) {
        return bound.error();
    }
    if (core::Status bound = sql.bind(2, record.responsibilityId); !bound) {
        return bound.error();
    }
    if (core::Status bound = sql.bind(3, record.fileName); !bound) {
        return bound.error();
    }
    if (core::Status bound = sql.bind(4, record.mimeType); !bound) {
        return bound.error();
    }
    if (core::Status bound = sql.bind(5, record.sizeBytes); !bound) {
        return bound.error();
    }
    if (core::Status bound = sql.bind(6, record.storagePath); !bound) {
        return bound.error();
    }
    if (core::Status bound = sql.bind(7, record.checksum); !bound) {
        return bound.error();
    }
    if (core::Status bound = sql.bind(8, toEpochSeconds(record.createdAt)); !bound) {
        return bound.error();
    }
    if (core::Status bound = sql.bind(9, record.contentKind); !bound) {
        return bound.error();
    }
    if (record.embeddedContent) {
        if (core::Status bound = sql.bindBlob(10, record.embeddedContent->data(),
                                             static_cast<int>(record.embeddedContent->size()));
            !bound) {
            return bound.error();
        }
    } else if (core::Status bound = sql.bindNull(10); !bound) {
        return bound.error();
    }
    if (core::Status bound = sql.bind(11, toEpochSeconds(*record.updatedAt)); !bound) {
        return bound.error();
    }
    auto row = sql.step();
    if (!row) {
        return row.error();
    }
    return record;
}

core::Result<std::optional<AttachmentRecord>> AttachmentRepository::get(const std::string& id) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kAttachmentColumns
                                          + " FROM responsibility_attachments WHERE id = ? AND deleted_at IS NULL");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, id); !bound) {
        return bound.error();
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    if (row.value() == StepResult::Done) {
        return std::optional<AttachmentRecord>{};
    }
    return std::optional<AttachmentRecord>{readAttachment(statement.value())};
}

core::Result<std::vector<AttachmentRecord>> AttachmentRepository::listForResponsibility(
    const std::string& responsibilityId) const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kAttachmentColumns
                                          + " FROM responsibility_attachments WHERE responsibility_id = ? "
                                            "AND deleted_at IS NULL ORDER BY created_at, id");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, responsibilityId); !bound) {
        return bound.error();
    }
    std::vector<AttachmentRecord> result;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        result.push_back(readAttachment(statement.value()));
    }
    return result;
}

core::Result<std::vector<AttachmentRecord>> AttachmentRepository::listAll() const
{
    auto statement = connection_->prepare(std::string("SELECT ") + kAttachmentColumns
                                          + " FROM responsibility_attachments WHERE deleted_at IS NULL "
                                            "ORDER BY created_at, id");
    if (!statement) {
        return statement.error();
    }
    std::vector<AttachmentRecord> result;
    for (;;) {
        auto row = statement.value().step();
        if (!row) {
            return row.error();
        }
        if (row.value() == StepResult::Done) {
            break;
        }
        result.push_back(readAttachment(statement.value()));
    }
    return result;
}

core::Status AttachmentRepository::update(AttachmentRecord record)
{
    if (core::Status valid = validateRecord(record); !valid) {
        return valid;
    }
    record.updatedAt = now();
    auto statement = connection_->prepare(
        "UPDATE responsibility_attachments SET responsibility_id = ?, file_name = ?, mime_type = ?, "
        "size_bytes = ?, storage_path = ?, checksum = ?, content_kind = ?, embedded_content = ?, "
        "updated_at = ?, revision = revision + 1 WHERE id = ? AND revision = ? AND deleted_at IS NULL");
    if (!statement) {
        return statement.error();
    }
    Statement& sql = statement.value();
    if (core::Status bound = sql.bind(1, record.responsibilityId); !bound) {
        return bound;
    }
    if (core::Status bound = sql.bind(2, record.fileName); !bound) {
        return bound;
    }
    if (core::Status bound = sql.bind(3, record.mimeType); !bound) {
        return bound;
    }
    if (core::Status bound = sql.bind(4, record.sizeBytes); !bound) {
        return bound;
    }
    if (core::Status bound = sql.bind(5, record.storagePath); !bound) {
        return bound;
    }
    if (core::Status bound = sql.bind(6, record.checksum); !bound) {
        return bound;
    }
    if (core::Status bound = sql.bind(7, record.contentKind); !bound) {
        return bound;
    }
    if (record.embeddedContent) {
        if (core::Status bound = sql.bindBlob(8, record.embeddedContent->data(),
                                             static_cast<int>(record.embeddedContent->size()));
            !bound) {
            return bound;
        }
    } else if (core::Status bound = sql.bindNull(8); !bound) {
        return bound;
    }
    if (core::Status bound = sql.bind(9, toEpochSeconds(*record.updatedAt)); !bound) {
        return bound;
    }
    if (core::Status bound = sql.bind(10, record.id); !bound) {
        return bound;
    }
    if (core::Status bound = sql.bind(11, record.revision); !bound) {
        return bound;
    }
    auto row = sql.step();
    if (!row) {
        return row.error();
    }
    if (connection_->changes() == 0) {
        auto existing = get(record.id);
        if (!existing) {
            return existing.error();
        }
        if (!existing.value()) {
            return core::makeError(core::ErrorCode::NotFound, "no such attachment", record.id);
        }
        return core::makeError(core::ErrorCode::Conflict,
                               "record changed since it was read (stale revision)", record.id);
    }
    return core::Status{};
}

core::Status AttachmentRepository::remove(const std::string& id)
{
    const auto stamp = toEpochSeconds(now());
    auto statement = connection_->prepare(
        "UPDATE responsibility_attachments SET deleted_at = ?, updated_at = ?, revision = revision + 1 "
        "WHERE id = ? AND deleted_at IS NULL");
    if (!statement) {
        return statement.error();
    }
    if (core::Status bound = statement.value().bind(1, stamp); !bound) {
        return bound;
    }
    if (core::Status bound = statement.value().bind(2, stamp); !bound) {
        return bound;
    }
    if (core::Status bound = statement.value().bind(3, id); !bound) {
        return bound;
    }
    auto row = statement.value().step();
    if (!row) {
        return row.error();
    }
    if (connection_->changes() == 0) {
        return core::makeError(core::ErrorCode::NotFound, "no such attachment", id);
    }
    return core::Status{};
}

// ---------------------------------------------------------------------------
// Health check
// ---------------------------------------------------------------------------
core::Result<AttachmentCheckReport> checkAttachments(const std::string& databasePath)
{
    auto connection = Connection::open(databasePath, OpenMode::ReadOnly);
    if (!connection) {
        return connection.error();
    }
    AttachmentRepository repository(connection.value());
    auto attachments = repository.listAll();
    if (!attachments) {
        return attachments.error();
    }

    AttachmentCheckReport report;
    const fs::path database = pathFromUtf8(databasePath);
    for (const AttachmentRecord& record : attachments.value()) {
        AttachmentCheck check;
        check.attachmentId = record.id;
        check.responsibilityId = record.responsibilityId;
        check.fileName = record.fileName;
        check.reference = record.storagePath;
        check.sizeBytes = record.sizeBytes;
        if (record.contentKind == "embedded" || record.embeddedContent.has_value()) {
            check.status = AttachmentFileStatus::Embedded;
            ++report.embeddedCount;
        } else {
            ++report.externalCount;
            const fs::path resolved = resolveAttachmentPath(database, record.storagePath);
            check.resolvedPath = pathToUtf8(resolved);
            std::error_code ec;
            const bool present = fs::is_regular_file(resolved, ec) && !ec;
            check.status = present ? AttachmentFileStatus::Present : AttachmentFileStatus::Missing;
            if (!present) {
                ++report.missingCount;
            } else if (!isInside(resolved, database.parent_path())) {
                report.movingDatabaseOnlyWouldOmit = true;
            }
        }
        report.entries.push_back(std::move(check));
    }
    return report;
}

// ---------------------------------------------------------------------------
// Relocation
// ---------------------------------------------------------------------------
core::Result<RelocationResult> relocateAttachments(const std::string& databasePath,
                                                   const std::string& sourceRoot,
                                                   const std::string& destinationRoot, bool copy)
{
    auto status = inspectDatabase(databasePath);
    if (!status) {
        return status.error();
    }
    if (status.value().kind != DatabaseKind::CurrentEquilorien) {
        return core::makeError(core::ErrorCode::InvalidArgument,
                               "not a current Equilorien database: " + std::string(toString(status.value().kind)),
                               databasePath);
    }
    auto connection = Connection::open(databasePath, OpenMode::ReadWrite);
    if (!connection) {
        return connection.error();
    }
    AttachmentRepository repository(connection.value());
    auto attachments = repository.listAll();
    if (!attachments) {
        return attachments.error();
    }

    auto transaction = Transaction::begin(connection.value());
    if (!transaction) {
        return transaction.error();
    }

    const fs::path database = pathFromUtf8(databasePath);
    const fs::path source = pathFromUtf8(sourceRoot);
    const fs::path destination = pathFromUtf8(destinationRoot);
    RelocationResult result;

    for (AttachmentRecord record : attachments.value()) {
        if (record.contentKind == "embedded" || record.embeddedContent.has_value()) {
            continue;
        }
        const fs::path stored = pathFromUtf8(record.storagePath);
        const fs::path from = stored.is_absolute() ? stored : (source / stored).lexically_normal();
        std::error_code ec;
        if (!fs::is_regular_file(from, ec) || ec) {
            result.missing.push_back(record.storagePath);
            continue;
        }
        const fs::path relative = stored.is_absolute() ? fs::path(record.fileName) : stored;
        const fs::path to = (destination / relative).lexically_normal();
        fs::create_directories(to.parent_path(), ec);
        if (ec) {
            return core::makeError(core::ErrorCode::Io, "cannot create attachment directory: " + ec.message(),
                                   pathToUtf8(to.parent_path()));
        }
        if (copy) {
            fs::copy_file(from, to, fs::copy_options::overwrite_existing, ec);
        } else {
            fs::rename(from, to, ec);
            if (ec) {
                // Different volumes: fall back to copy + remove.
                ec.clear();
                fs::copy_file(from, to, fs::copy_options::overwrite_existing, ec);
                if (!ec) {
                    std::error_code ignored;
                    fs::remove(from, ignored);
                }
            }
        }
        if (ec) {
            return core::makeError(core::ErrorCode::Io, "cannot relocate attachment: " + ec.message(),
                                   pathToUtf8(from));
        }
        record.storagePath = makeAttachmentReference(database, to);
        if (core::Status updated = repository.update(record); !updated) {
            return updated.error();
        }
        ++result.movedFiles;
        ++result.rewrittenReferences;
    }

    if (const auto committed = transaction.value().commit(); !committed) {
        return committed.error();
    }
    return result;
}

// ---------------------------------------------------------------------------
// Export package
// ---------------------------------------------------------------------------
core::Result<ExportPackageResult> exportPackage(const std::string& databasePath,
                                                const std::string& destinationDirectory)
{
    auto status = inspectDatabase(databasePath);
    if (!status) {
        return status.error();
    }
    if (status.value().kind != DatabaseKind::CurrentEquilorien) {
        return core::makeError(core::ErrorCode::InvalidArgument,
                               "not a current Equilorien database: " + std::string(toString(status.value().kind)),
                               databasePath);
    }

    const fs::path destination = pathFromUtf8(destinationDirectory);
    std::error_code ec;
    fs::create_directories(destination, ec);
    if (ec) {
        return core::makeError(core::ErrorCode::Io, "cannot create package directory: " + ec.message(),
                               destinationDirectory);
    }

    ExportPackageResult result;
    const fs::path databaseCopy = destination / "equilorien.db";
    auto transferred = prepareForTransfer(databasePath, pathToUtf8(databaseCopy));
    if (!transferred) {
        return transferred.error();
    }
    result.databasePath = pathToUtf8(databaseCopy);

    auto sourceConnection = Connection::open(databasePath, OpenMode::ReadOnly);
    if (!sourceConnection) {
        return sourceConnection.error();
    }
    AttachmentRepository sourceRepository(sourceConnection.value());
    auto attachments = sourceRepository.listAll();
    if (!attachments) {
        return attachments.error();
    }

    const fs::path sourceDatabase = pathFromUtf8(databasePath);
    const fs::path attachmentsDirectory = destination / "attachments";
    result.attachmentsDirectory = pathToUtf8(attachmentsDirectory);

    ConnectionOptions copyOptions;
    copyOptions.useWal = false; // the package must stay a single self-contained file
    auto copyConnection = Connection::open(result.databasePath, OpenMode::ReadWrite, copyOptions);
    if (!copyConnection) {
        return copyConnection.error();
    }

    for (const AttachmentRecord& record : attachments.value()) {
        PackagedAttachment packaged;
        packaged.attachmentId = record.id;
        packaged.fileName = record.fileName;
        packaged.originalReference = record.storagePath;
        if (record.contentKind == "embedded" || record.embeddedContent.has_value()) {
            packaged.embedded = true;
            result.attachments.push_back(std::move(packaged));
            continue;
        }
        const fs::path from = resolveAttachmentPath(sourceDatabase, record.storagePath);
        if (!fs::is_regular_file(from, ec) || ec) {
            packaged.missing = true;
            ++result.missingCount;
            result.attachments.push_back(std::move(packaged));
            continue;
        }
        const fs::path target = attachmentsDirectory / record.id / pathFromUtf8(record.fileName).filename();
        fs::create_directories(target.parent_path(), ec);
        if (ec) {
            return core::makeError(core::ErrorCode::Io, "cannot create package attachment directory: " + ec.message(),
                                   pathToUtf8(target.parent_path()));
        }
        fs::copy_file(from, target, fs::copy_options::overwrite_existing, ec);
        if (ec) {
            return core::makeError(core::ErrorCode::Io, "cannot copy attachment: " + ec.message(), pathToUtf8(from));
        }
        packaged.packagedReference = makeAttachmentReference(databaseCopy, target);

        // Point the packaged database at the packaged file.
        auto update = copyConnection.value().prepare(
            "UPDATE responsibility_attachments SET storage_path = ? WHERE id = ?");
        if (!update) {
            return update.error();
        }
        if (core::Status bound = update.value().bind(1, packaged.packagedReference); !bound) {
            return bound.error();
        }
        if (core::Status bound = update.value().bind(2, record.id); !bound) {
            return bound.error();
        }
        if (auto row = update.value().step(); !row) {
            return row.error();
        }
        result.attachments.push_back(std::move(packaged));
    }

    // Manifest: a small self-contained JSON document.
    const fs::path manifest = destination / "manifest.json";
    std::ofstream out(manifest, std::ios::binary);
    if (!out) {
        return core::makeError(core::ErrorCode::Io, "cannot write package manifest", pathToUtf8(manifest));
    }
    out << "{\n"
        << "  \"format\": \"equilorien-package\",\n"
        << "  \"schemaVersion\": 1,\n"
        << "  \"database\": \"equilorien.db\",\n"
        << "  \"attachments\": [";
    for (std::size_t i = 0; i < result.attachments.size(); ++i) {
        const PackagedAttachment& entry = result.attachments[i];
        out << (i == 0 ? "\n" : ",\n") << "    {\"id\": \"" << jsonEscape(entry.attachmentId) << "\", \"fileName\": \""
            << jsonEscape(entry.fileName) << "\", \"originalReference\": \""
            << jsonEscape(entry.originalReference) << "\", \"packagedReference\": \""
            << jsonEscape(entry.packagedReference) << "\", \"embedded\": " << (entry.embedded ? "true" : "false")
            << ", \"missing\": " << (entry.missing ? "true" : "false") << "}";
    }
    out << (result.attachments.empty() ? "" : "\n") << "  ]\n}\n";
    if (!out) {
        return core::makeError(core::ErrorCode::Io, "cannot write package manifest", pathToUtf8(manifest));
    }
    result.manifestPath = pathToUtf8(manifest);
    return result;
}

} // namespace equilorien::persistence
