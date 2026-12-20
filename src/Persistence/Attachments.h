#pragma once

#include "Core/Result.h"
#include "Persistence/Connection.h"
#include "Persistence/Records.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace equilorien::persistence {

// --- portable attachment references ----------------------------------------
// A stored reference is either relative to the database directory (portable:
// database and files move together) or absolute (only valid on this machine).

[[nodiscard]] bool isRelativeAttachmentReference(const std::string& reference);
[[nodiscard]] std::filesystem::path resolveAttachmentPath(const std::filesystem::path& databasePath,
                                                          const std::string& reference);
// Returns `filePath` relative to the database directory when it is inside it,
// otherwise the lexically normalised absolute path.
[[nodiscard]] std::string makeAttachmentReference(const std::filesystem::path& databasePath,
                                                  const std::filesystem::path& filePath);

// --- repository -------------------------------------------------------------
class AttachmentRepository {
public:
    explicit AttachmentRepository(Connection& connection) : connection_(&connection) {}

    core::Result<AttachmentRecord> insert(AttachmentRecord record);
    core::Result<std::optional<AttachmentRecord>> get(const std::string& id) const;
    core::Result<std::vector<AttachmentRecord>> listForResponsibility(const std::string& responsibilityId) const;
    core::Result<std::vector<AttachmentRecord>> listAll() const; // live rows only
    core::Status update(AttachmentRecord record);
    core::Status remove(const std::string& id); // soft delete

private:
    Connection* connection_;
};

// --- health checks ----------------------------------------------------------
enum class AttachmentFileStatus { Embedded, Present, Missing };

struct AttachmentCheck {
    std::string attachmentId;
    std::string responsibilityId;
    std::string fileName;
    std::string reference;
    std::string resolvedPath;
    AttachmentFileStatus status{AttachmentFileStatus::Missing};
    std::int64_t sizeBytes{0};
};

struct AttachmentCheckReport {
    std::vector<AttachmentCheck> entries;
    std::size_t externalCount{0};
    std::size_t embeddedCount{0};
    std::size_t missingCount{0};
    // At least one external file lives outside the database directory, so
    // moving only the database would leave it behind.
    bool movingDatabaseOnlyWouldOmit{false};

    [[nodiscard]] bool ok() const { return missingCount == 0; }
};

core::Result<AttachmentCheckReport> checkAttachments(const std::string& databasePath);

// --- relocation -------------------------------------------------------------
struct RelocationResult {
    std::size_t movedFiles{0};
    std::size_t rewrittenReferences{0};
    std::vector<std::string> missing;
};

// Moves (or copies with `copy`) every external attachment from `sourceRoot`
// into `destinationRoot`, keeping the reference's relative position, and
// rewrites the stored reference relative to the database directory.
core::Result<RelocationResult> relocateAttachments(const std::string& databasePath,
                                                   const std::string& sourceRoot,
                                                   const std::string& destinationRoot,
                                                   bool copy = false);

// --- export package ---------------------------------------------------------
struct PackagedAttachment {
    std::string attachmentId;
    std::string fileName;
    std::string originalReference;
    std::string packagedReference;
    bool embedded{false};
    bool missing{false};
};

struct ExportPackageResult {
    std::string databasePath;
    std::string manifestPath;
    std::string attachmentsDirectory;
    std::vector<PackagedAttachment> attachments;
    std::size_t missingCount{0};
};

// Consistent database copy plus every external attachment and a JSON manifest.
// Embedded attachments are already inside the copied database.
core::Result<ExportPackageResult> exportPackage(const std::string& databasePath,
                                                const std::string& destinationDirectory);

} // namespace equilorien::persistence
