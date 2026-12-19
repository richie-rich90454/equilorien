#include "TestHarness.h"

#include "Interoperability/Csv.h"

#include <string>
#include <utility>
#include <vector>

using namespace equilorien::interoperability;
namespace core = equilorien::core;

namespace {

CsvTable parseOrFail(std::string_view text, bool firstRowIsHeader = true)
{
    CsvParseOptions options;
    options.firstRowIsHeader = firstRowIsHeader;
    auto parsed = parseCsv(text, options);
    EXPECT_TRUE(parsed.hasValue());
    if (!parsed.hasValue()) {
        return CsvTable{};
    }
    return parsed.take();
}

CsvEvent sampleEvent()
{
    CsvEvent event;
    event.uid = "u-1";
    event.title = "Planning";
    event.startDate = core::LocalDate{2024, 1, 15};
    event.timeZone = "UTC";
    event.allDay = true;
    return event;
}

} // namespace

TEST(csvMappingPreviewAndValidation)
{
    const CsvTable table = parseOrFail(
        "title,start,when\n"
        "Team meeting,2024-01-15,09:00\n"
        "Bad row,not-a-date,10:00\n"
        ",2024-01-16,11:00\n");

    CsvImportOptions options;
    options.mapping = {{CsvField::Title, -1, "title"},
                       {CsvField::StartDate, -1, "start"},
                       {CsvField::StartTime, -1, "when"}};

    const auto preview = previewCsv(table, options);
    EXPECT_TRUE(preview.hasValue());
    if (!preview.hasValue()) {
        return;
    }
    EXPECT_EQ(preview.value().totalDataRows, std::size_t{3});
    EXPECT_EQ(preview.value().invalidRows, std::size_t{2});
    EXPECT_EQ(preview.value().rows.size(), std::size_t{3});
    if (preview.value().rows.size() == 3) {
        EXPECT_TRUE(preview.value().rows[0].issues.empty());
        EXPECT_EQ(preview.value().rows[0].event.title, std::string("Team meeting"));
        EXPECT_EQ(preview.value().rows[0].event.startDate.value_or(core::LocalDate{}), (core::LocalDate{2024, 1, 15}));
        EXPECT_FALSE(preview.value().rows[1].issues.empty());
        if (!preview.value().rows[1].issues.empty()) {
            EXPECT_EQ(preview.value().rows[1].issues[0].rowNumber, std::size_t{3});
        }
        EXPECT_FALSE(preview.value().rows[2].issues.empty());
    }

    CsvImportOptions indexOptions;
    indexOptions.mapping = {{CsvField::Title, 0, ""}, {CsvField::StartDate, 1, ""}};
    const auto indexPreview = previewCsv(table, indexOptions);
    EXPECT_TRUE(indexPreview.hasValue());
    if (indexPreview.hasValue()) {
        EXPECT_EQ(indexPreview.value().columns.size(), std::size_t{3});
        EXPECT_TRUE(indexPreview.value().columns[0] == CsvField::Title);
        EXPECT_TRUE(indexPreview.value().columns[1] == CsvField::StartDate);
        EXPECT_TRUE(indexPreview.value().columns[2] == CsvField::Ignore);
    }
}

TEST(csvQuotesAndEscapes)
{
    const std::vector<std::vector<std::string>> rows = {
        {"a,b", "quote\"inside", "line\nbreak", " padded "}};
    const std::string text = writeCsvRows(rows, {}, false);
    const CsvTable table = parseOrFail(text, false);
    EXPECT_EQ(table.rows.size(), std::size_t{1});
    if (!table.rows.empty()) {
        EXPECT_EQ(table.rows[0], rows[0]);
    }
}

TEST(csvFormulaInjectionIsProtected)
{
    CsvEvent event = sampleEvent();
    event.title = "=SUM(A1:A2)";
    event.location = "+1";
    event.notes = "@cmd";

    const CsvTable guarded = parseOrFail(exportCsv({event}));
    EXPECT_EQ(guarded.rows.size(), std::size_t{1});
    if (!guarded.rows.empty()) {
        EXPECT_EQ(guarded.rows[0][1], std::string("'=SUM(A1:A2)"));
        EXPECT_EQ(guarded.rows[0][8], std::string("'+1"));
        EXPECT_EQ(guarded.rows[0][9], std::string("'@cmd"));
    }

    CsvExportOptions rawOptions;
    rawOptions.protectFormulas = false;
    const CsvTable raw = parseOrFail(exportCsv({event}, rawOptions));
    if (!raw.rows.empty()) {
        EXPECT_EQ(raw.rows[0][1], std::string("=SUM(A1:A2)"));
    }

    const std::vector<std::vector<std::string>> numeric = {{"-5", "=1+1"}};
    const CsvTable protectedNumeric = parseOrFail(writeCsvRows(numeric, {}, true));
    if (!protectedNumeric.rows.empty()) {
        EXPECT_EQ(protectedNumeric.rows[0][0], std::string("'-5"));
        EXPECT_EQ(protectedNumeric.rows[0][1], std::string("'=1+1"));
    }
}

TEST(csvMissingValueBehavior)
{
    const CsvTable table = parseOrFail("uid,title,startDate,endDate\nm-1,Thing,2024-01-15,NA\n");
    CsvImportOptions options;
    options.mapping = {{CsvField::Uid, -1, "uid"},
                       {CsvField::Title, -1, "title"},
                       {CsvField::StartDate, -1, "startDate"},
                       {CsvField::EndDate, -1, "endDate"}};

    const auto omitted = previewCsv(table, options);
    EXPECT_TRUE(omitted.hasValue());
    if (omitted.hasValue()) {
        EXPECT_EQ(omitted.value().invalidRows, std::size_t{0});
        EXPECT_FALSE(omitted.value().rows[0].event.endDate.has_value());
    }

    options.missingPolicy = CsvMissingPolicy::Literal;
    const auto literal = previewCsv(table, options);
    EXPECT_TRUE(literal.hasValue());
    if (literal.hasValue()) {
        EXPECT_EQ(literal.value().invalidRows, std::size_t{1});
    }

    const CsvTable titleTable = parseOrFail("uid,title,startDate\nt-1,NA,2024-01-15\n");
    options.mapping = {{CsvField::Uid, -1, "uid"},
                       {CsvField::Title, -1, "title"},
                       {CsvField::StartDate, -1, "startDate"}};

    const auto literalTitle = previewCsv(titleTable, options);
    EXPECT_TRUE(literalTitle.hasValue());
    if (literalTitle.hasValue()) {
        EXPECT_EQ(literalTitle.value().rows[0].event.title, std::string("NA"));
    }

    options.missingPolicy = CsvMissingPolicy::Omit;
    const auto emptyTitle = previewCsv(titleTable, options);
    EXPECT_TRUE(emptyTitle.hasValue());
    if (emptyTitle.hasValue()) {
        EXPECT_EQ(emptyTitle.value().rows[0].event.title, std::string(""));
        EXPECT_EQ(emptyTitle.value().invalidRows, std::size_t{1});
    }
}

TEST(csvDuplicatePolicies)
{
    const CsvTable table = parseOrFail("uid,title,startDate\ndup,First,2024-01-15\ndup,Second,2024-01-16\n");
    CsvImportOptions options;
    options.mapping = {{CsvField::Uid, -1, "uid"},
                       {CsvField::Title, -1, "title"},
                       {CsvField::StartDate, -1, "startDate"}};

    options.duplicatePolicy = CsvDuplicatePolicy::Skip;
    auto outcome = planCsvImport(table, options);
    EXPECT_TRUE(outcome.valid());
    EXPECT_FALSE(outcome.plan.importId.empty());
    EXPECT_EQ(outcome.plan.rows.size(), std::size_t{2});
    if (outcome.plan.rows.size() == 2) {
        EXPECT_TRUE(outcome.plan.rows[0].action == CsvPlanAction::Create);
        EXPECT_TRUE(outcome.plan.rows[1].action == CsvPlanAction::Skip);
    }

    options.duplicatePolicy = CsvDuplicatePolicy::Replace;
    outcome = planCsvImport(table, options);
    EXPECT_TRUE(outcome.valid());
    if (outcome.plan.rows.size() == 2) {
        EXPECT_TRUE(outcome.plan.rows[0].action == CsvPlanAction::Skip);
        EXPECT_TRUE(outcome.plan.rows[1].action == CsvPlanAction::Create);
    }

    options.duplicatePolicy = CsvDuplicatePolicy::Keep;
    outcome = planCsvImport(table, options);
    EXPECT_TRUE(outcome.valid());
    if (outcome.plan.rows.size() == 2) {
        EXPECT_TRUE(outcome.plan.rows[0].action == CsvPlanAction::Create);
        EXPECT_TRUE(outcome.plan.rows[1].action == CsvPlanAction::Create);
        EXPECT_TRUE(outcome.plan.rows[0].event.uid != outcome.plan.rows[1].event.uid);
    }

    options.existing = {sampleEvent()}; // uid "u-1"
    const CsvTable existingTable = parseOrFail("uid,title,startDate\nu-1,New title,2024-02-01\n");
    options.duplicatePolicy = CsvDuplicatePolicy::Replace;
    outcome = planCsvImport(existingTable, options);
    EXPECT_TRUE(outcome.valid());
    if (outcome.plan.rows.size() == 1) {
        EXPECT_TRUE(outcome.plan.rows[0].action == CsvPlanAction::Update);
        EXPECT_TRUE(outcome.plan.rows[0].previous.has_value());
        if (outcome.plan.rows[0].previous) {
            EXPECT_EQ(outcome.plan.rows[0].previous->title, std::string("Planning"));
        }
    }

    options.duplicatePolicy = CsvDuplicatePolicy::Skip;
    outcome = planCsvImport(existingTable, options);
    EXPECT_TRUE(outcome.valid());
    if (outcome.plan.rows.size() == 1) {
        EXPECT_TRUE(outcome.plan.rows[0].action == CsvPlanAction::Skip);
    }
}

TEST(csvPlanIsAllOrNothing)
{
    const CsvTable table = parseOrFail("uid,title,startDate\ngood,Good,2024-01-15\nbad,Missing date,\n");
    CsvImportOptions options;
    options.mapping = {{CsvField::Uid, -1, "uid"},
                       {CsvField::Title, -1, "title"},
                       {CsvField::StartDate, -1, "startDate"}};

    const auto outcome = planCsvImport(table, options);
    EXPECT_FALSE(outcome.valid());
    EXPECT_TRUE(outcome.plan.rows.empty());
    EXPECT_FALSE(outcome.issues.empty());
    if (!outcome.issues.empty()) {
        EXPECT_EQ(outcome.issues[0].rowNumber, std::size_t{3});
    }
}

TEST(csvPlanCanBeReverted)
{
    const CsvTable table = parseOrFail("uid,title,startDate\nr-1,Thing,2024-01-15\n");
    CsvImportOptions options;
    options.mapping = {{CsvField::Uid, -1, "uid"},
                       {CsvField::Title, -1, "title"},
                       {CsvField::StartDate, -1, "startDate"}};

    const auto outcome = planCsvImport(table, options);
    EXPECT_TRUE(outcome.valid());
    EXPECT_EQ(outcome.plan.rows.size(), std::size_t{1});

    const CsvImportPlan inverse = revertCsvPlan(outcome.plan);
    EXPECT_TRUE(inverse.importId != outcome.plan.importId);
    EXPECT_EQ(inverse.rows.size(), std::size_t{1});
    if (!inverse.rows.empty()) {
        EXPECT_TRUE(inverse.rows[0].action == CsvPlanAction::Delete);
        EXPECT_EQ(inverse.rows[0].event.uid, std::string("r-1"));
    }
}

TEST(csvParseErrors)
{
    EXPECT_FALSE(parseCsv("\"unterminated").hasValue());
    EXPECT_FALSE(parseCsv("a\"b,c\n").hasValue());
}
