#include "Persistence/Attachments.h"
#include "Persistence/Connection.h"
#include "Persistence/Database.h"
#include "Persistence/Repositories.h"
#include "Persistence/Statement.h"

#include "TestHarness.h"
#include "TestSupport.h"

#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>

using namespace equilorien;
using namespace equilorien::persistence;

namespace {

namespace fs = std::filesystem;

class Fixture {
public:
    Fixture()
    {
        path_ = dir_.file("workspace.db");
        if (!createNewDatabase(path_).ok()) {
            throw std::runtime_error("could not create the test database");
        }
        auto opened = Connection::open(path_, OpenMode::ReadWrite);
        if (!opened) {
            throw std::runtime_error(opened.error().describe());
        }
        connection_ = std::move(opened.value());
    }

    Connection& connection() { return connection_; }
    const std::string& path() const { return path_; }
    testing::TempDir& dir() { return dir_; }

private:
    testing::TempDir dir_;
    std::string path_;
    Connection connection_;
};

std::string insertResponsibility(Connection& connection)
{
    ResponsibilityRepository repository(connection);
    ResponsibilityRecord record;
    record.title = "Has attachments";
    auto inserted = repository.insert(record);
    if (!inserted) {
        throw std::runtime_error(inserted.error().describe());
    }
    return inserted.value().id;
}

void writeFile(const fs::path& path, const std::string& content)
{
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary);
    out << content;
}

} // namespace

TEST(attachmentReferenceIsRelativeToTheDatabaseDirectory)
{
    testing::TempDir dir;
    const fs::path database = fs::path(dir.file("nested")) / "workspace.db";
    fs::create_directories(database.parent_path());
    const fs::path file = database.parent_path() / "attachments" / "notes.txt";

    const std::string reference = makeAttachmentReference(database, file);
    EXPECT_TRUE(isRelativeAttachmentReference(reference));
    EXPECT_EQ(resolveAttachmentPath(database, reference), file.lexically_normal());

    // Outside the database directory the reference stays absolute.
    const fs::path outside = fs::path(dir.file("elsewhere.txt"));
    const std::string absolute = makeAttachmentReference(database, outside);
    EXPECT_FALSE(isRelativeAttachmentReference(absolute));
    EXPECT_EQ(resolveAttachmentPath(database, absolute), outside.lexically_normal());
}

TEST(attachmentRepositoryRoundTripsExternalAndEmbeddedContent)
{
    Fixture fixture;
    Connection& connection = fixture.connection();
    const std::string responsibilityId = insertResponsibility(connection);
    AttachmentRepository repository(connection);

    AttachmentRecord external;
    external.responsibilityId = responsibilityId;
    external.fileName = "syllabus.pdf";
    external.mimeType = "application/pdf";
    external.storagePath = "attachments/syllabus.pdf";
    auto insertedExternal = repository.insert(external);
    EXPECT_TRUE(insertedExternal.hasValue());
    if (insertedExternal.hasValue()) {
        EXPECT_EQ(insertedExternal.value().contentKind, std::string("external"));
        EXPECT_FALSE(insertedExternal.value().embeddedContent.has_value());
    }

    const std::string binary("ab\0cd", 5);
    AttachmentRecord embedded;
    embedded.responsibilityId = responsibilityId;
    embedded.fileName = "scan.bin";
    embedded.contentKind = "embedded";
    embedded.embeddedContent = binary;
    auto insertedEmbedded = repository.insert(embedded);
    EXPECT_TRUE(insertedEmbedded.hasValue());
    if (insertedEmbedded.hasValue()) {
        EXPECT_EQ(insertedEmbedded.value().sizeBytes, std::int64_t{5});
        EXPECT_TRUE(insertedEmbedded.value().storagePath.rfind("embedded:", 0) == 0);
        auto reread = repository.get(insertedEmbedded.value().id);
        EXPECT_TRUE(reread.hasValue());
        if (reread.hasValue() && reread.value().has_value()) {
            EXPECT_TRUE(reread.value()->embeddedContent.has_value());
            EXPECT_EQ(*reread.value()->embeddedContent, binary);
        }
    }

    auto listed = repository.listForResponsibility(responsibilityId);
    EXPECT_TRUE(listed.hasValue());
    if (listed.hasValue()) {
        EXPECT_EQ(listed.value().size(), std::size_t{2});
    }

    if (insertedExternal.hasValue()) {
        EXPECT_TRUE(repository.remove(insertedExternal.value().id).ok());
        auto afterRemove = repository.listForResponsibility(responsibilityId);
        EXPECT_TRUE(afterRemove.hasValue());
        if (afterRemove.hasValue()) {
            EXPECT_EQ(afterRemove.value().size(), std::size_t{1});
        }
    }
}

TEST(attachmentCheckDetectsMissingFilesAndOutsideReferences)
{
    Fixture fixture;
    Connection& connection = fixture.connection();
    const std::string responsibilityId = insertResponsibility(connection);
    AttachmentRepository repository(connection);

    AttachmentRecord outside;
    outside.responsibilityId = responsibilityId;
    outside.fileName = "outside.txt";
    // A different scratch directory: genuinely outside the database directory.
    testing::TempDir outsideDir;
    outside.storagePath = outsideDir.file("outside.txt");
    writeFile(fs::path(outside.storagePath), "external");
    EXPECT_TRUE(repository.insert(outside).hasValue());

    AttachmentRecord missing;
    missing.responsibilityId = responsibilityId;
    missing.fileName = "missing.txt";
    missing.storagePath = "attachments/missing.txt";
    EXPECT_TRUE(repository.insert(missing).hasValue());

    auto report = checkAttachments(fixture.path());
    EXPECT_TRUE(report.hasValue());
    if (!report.hasValue()) {
        return;
    }
    EXPECT_EQ(report.value().externalCount, std::size_t{2});
    EXPECT_EQ(report.value().missingCount, std::size_t{1});
    EXPECT_FALSE(report.value().ok());
    // The present file lives outside the database directory.
    EXPECT_TRUE(report.value().movingDatabaseOnlyWouldOmit);

    // A relative reference inside the database directory does not block a move.
    Fixture local;
    const std::string localResponsibility = insertResponsibility(local.connection());
    AttachmentRepository localRepository(local.connection());
    AttachmentRecord inside;
    inside.responsibilityId = localResponsibility;
    inside.fileName = "inside.txt";
    inside.storagePath = "attachments/inside.txt";
    writeFile(fs::path(local.path()).parent_path() / inside.storagePath, "portable");
    EXPECT_TRUE(localRepository.insert(inside).hasValue());
    auto localReport = checkAttachments(local.path());
    EXPECT_TRUE(localReport.hasValue());
    if (localReport.hasValue()) {
        EXPECT_TRUE(localReport.value().ok());
        EXPECT_FALSE(localReport.value().movingDatabaseOnlyWouldOmit);
    }
}

TEST(attachmentRelocationMovesFilesAndRewritesReferences)
{
    Fixture fixture;
    Connection& connection = fixture.connection();
    const std::string responsibilityId = insertResponsibility(connection);
    AttachmentRepository repository(connection);

    const fs::path sourceRoot = fs::path(fixture.dir().file("old-root"));
    const fs::path destinationRoot = fs::path(fixture.dir().file("new-root"));
    writeFile(sourceRoot / "attachments" / "data.csv", "a,b\n1,2\n");

    AttachmentRecord record;
    record.responsibilityId = responsibilityId;
    record.fileName = "data.csv";
    record.storagePath = "attachments/data.csv";
    EXPECT_TRUE(repository.insert(record).hasValue());

    auto relocated = relocateAttachments(fixture.path(), sourceRoot.string(), destinationRoot.string());
    EXPECT_TRUE(relocated.hasValue());
    if (relocated.hasValue()) {
        EXPECT_EQ(relocated.value().movedFiles, std::size_t{1});
        EXPECT_EQ(relocated.value().rewrittenReferences, std::size_t{1});
        EXPECT_TRUE(relocated.value().missing.empty());
    }
    EXPECT_TRUE(fs::exists(destinationRoot / "attachments" / "data.csv"));
    EXPECT_FALSE(fs::exists(sourceRoot / "attachments" / "data.csv"));

    auto listed = repository.listAll();
    EXPECT_TRUE(listed.hasValue());
    if (listed.hasValue() && !listed.value().empty()) {
        EXPECT_EQ(listed.value().front().storagePath,
                  makeAttachmentReference(fs::path(fixture.path()),
                                          destinationRoot / "attachments" / "data.csv"));
    }

    // The relocated package is healthy again.
    auto report = checkAttachments(fixture.path());
    EXPECT_TRUE(report.hasValue());
    if (report.hasValue()) {
        EXPECT_TRUE(report.value().ok());
    }
}

TEST(exportPackageIncludesExternalAttachmentsAndManifest)
{
    Fixture fixture;
    Connection& connection = fixture.connection();
    const std::string responsibilityId = insertResponsibility(connection);
    AttachmentRepository repository(connection);

    const fs::path attachmentFile = fs::path(fixture.path()).parent_path() / "attachments" / "essay.txt";
    writeFile(attachmentFile, "draft");

    AttachmentRecord record;
    record.responsibilityId = responsibilityId;
    record.fileName = "essay.txt";
    record.storagePath = "attachments/essay.txt";
    auto inserted = repository.insert(record);
    EXPECT_TRUE(inserted.hasValue());

    const std::string packageDirectory = fixture.dir().file("package");
    auto package = exportPackage(fixture.path(), packageDirectory);
    EXPECT_TRUE(package.hasValue());
    if (!package.hasValue()) {
        return;
    }
    EXPECT_TRUE(fs::exists(package.value().manifestPath));
    EXPECT_TRUE(fs::exists(package.value().databasePath));
    EXPECT_EQ(package.value().attachments.size(), std::size_t{1});
    EXPECT_EQ(package.value().missingCount, std::size_t{0});
    if (!package.value().attachments.empty()) {
        EXPECT_FALSE(package.value().attachments.front().packagedReference.empty());
        EXPECT_TRUE(fs::exists(resolveAttachmentPath(fs::path(package.value().databasePath),
                                                    package.value().attachments.front().packagedReference)));
    }

    // The packaged database is healthy and self-contained.
    auto report = checkAttachments(package.value().databasePath);
    EXPECT_TRUE(report.hasValue());
    if (report.hasValue()) {
        EXPECT_TRUE(report.value().ok());
        EXPECT_FALSE(report.value().movingDatabaseOnlyWouldOmit);
    }
}
