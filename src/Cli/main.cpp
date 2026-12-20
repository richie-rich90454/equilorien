#include "Commands.h"

#include <iostream>
#include <string>
#include <vector>

int main(int argc, char** argv)
{
    std::vector<std::string> args;
    args.reserve(static_cast<std::size_t>(argc > 0 ? argc - 1 : 0));
    for (int i = 1; i < argc; ++i) {
        args.emplace_back(argv[i]);
    }

    if (args.empty() || args.front() == "--help" || args.front() == "-h") {
        equilorien::cli::printUsage(std::cout);
        return args.empty() ? 2 : 0;
    }

    const std::string command = args.front();
    const std::vector<std::string> rest(args.begin() + 1, args.end());

    if (command == "validate-database") {
        return equilorien::cli::runValidateDatabase(rest);
    }
    if (command == "evaluate-scenario") {
        return equilorien::cli::runEvaluateScenario(rest);
    }
    if (command == "validate-plan") {
        return equilorien::cli::runValidatePlan(rest);
    }
    if (command == "benchmark") {
        return equilorien::cli::runBenchmark(rest);
    }
    if (command == "inspect-profile") {
        return equilorien::cli::runInspectProfile(rest);
    }
    if (command == "list-presets") {
        return equilorien::cli::runListPresets(rest);
    }
    if (command == "create-database") {
        return equilorien::cli::runCreateDatabase(rest);
    }
    if (command == "import-ics") {
        return equilorien::cli::runImportIcs(rest);
    }
    if (command == "export-ics") {
        return equilorien::cli::runExportIcs(rest);
    }
    if (command == "prepare-transfer") {
        return equilorien::cli::runPrepareTransfer(rest);
    }
    if (command == "attachments-check") {
        return equilorien::cli::runAttachmentsCheck(rest);
    }
    if (command == "attachments-relocate") {
        return equilorien::cli::runAttachmentsRelocate(rest);
    }
    if (command == "export-package") {
        return equilorien::cli::runExportPackage(rest);
    }
    if (command == "import-csv") {
        return equilorien::cli::runImportCsv(rest);
    }
    if (command == "export-csv") {
        return equilorien::cli::runExportCsv(rest);
    }
    if (command == "export-scenario") {
        return equilorien::cli::runExportScenario(rest);
    }
    if (command == "export-document") {
        return equilorien::cli::runExportDocument(rest);
    }
    if (command == "import-document") {
        return equilorien::cli::runImportDocument(rest);
    }

    std::cerr << "error: unknown command '" << command << "'\n";
    equilorien::cli::printUsage(std::cerr);
    return 2;
}
