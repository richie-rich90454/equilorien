#pragma once

#include <ostream>
#include <string>
#include <vector>

namespace equilorien::cli {

void printUsage(std::ostream& out);

int runValidateDatabase(const std::vector<std::string>& args);
int runEvaluateScenario(const std::vector<std::string>& args);
int runValidatePlan(const std::vector<std::string>& args);
int runBenchmark(const std::vector<std::string>& args);
int runInspectProfile(const std::vector<std::string>& args);
int runListPresets(const std::vector<std::string>& args);
int runCreateDatabase(const std::vector<std::string>& args);
int runImportIcs(const std::vector<std::string>& args);
int runExportIcs(const std::vector<std::string>& args);
int runPrepareTransfer(const std::vector<std::string>& args);
int runAttachmentsCheck(const std::vector<std::string>& args);
int runAttachmentsRelocate(const std::vector<std::string>& args);
int runExportPackage(const std::vector<std::string>& args);
int runImportCsv(const std::vector<std::string>& args);
int runExportCsv(const std::vector<std::string>& args);
int runExportScenario(const std::vector<std::string>& args);
int runExportDocument(const std::vector<std::string>& args);
int runImportDocument(const std::vector<std::string>& args);

} // namespace equilorien::cli
