set(FIXTURES ${CMAKE_CURRENT_SOURCE_DIR}/fixtures)

add_test(NAME cli_help COMMAND equilorien-cli --help)
add_test(NAME cli_benchmark_reference COMMAND equilorien-cli benchmark reference-150)
add_test(NAME cli_scenario_reference COMMAND equilorien-cli evaluate-scenario ${FIXTURES}/scenario-example.json)
add_test(NAME cli_profile_inspect COMMAND equilorien-cli inspect-profile ${FIXTURES}/profile-example.json)
add_test(NAME cli_list_presets COMMAND equilorien-cli list-presets)
add_test(NAME cli_plan_valid COMMAND equilorien-cli validate-plan ${FIXTURES}/plan-valid.json)
add_test(NAME cli_plan_conflict COMMAND equilorien-cli validate-plan ${FIXTURES}/plan-conflicting.json)
set_tests_properties(cli_plan_conflict PROPERTIES WILL_FAIL TRUE)
add_test(NAME cli_unknown_command COMMAND equilorien-cli not-a-command)
set_tests_properties(cli_unknown_command PROPERTIES WILL_FAIL TRUE)

# Structured output.
add_test(NAME cli_scenario_json COMMAND equilorien-cli evaluate-scenario ${FIXTURES}/scenario-example.json --json)
add_test(NAME cli_presets_json COMMAND equilorien-cli list-presets --json)
add_test(NAME cli_profile_json COMMAND equilorien-cli inspect-profile ${FIXTURES}/profile-example.json --json)
add_test(NAME cli_benchmark_json COMMAND equilorien-cli benchmark synthetic-small --json)

# Versioned interchange documents.
add_test(NAME cli_import_profile COMMAND equilorien-cli import-document profile ${FIXTURES}/profile-example.json)
add_test(NAME cli_import_workspace_json
    COMMAND equilorien-cli import-document workspace ${FIXTURES}/workspace-example.json --json)
add_test(NAME cli_import_availability_json
    COMMAND equilorien-cli import-document availability ${FIXTURES}/availability-example.json --json)
add_test(NAME cli_import_plan COMMAND equilorien-cli import-document plan ${FIXTURES}/plan-valid.json)
add_test(NAME cli_export_plan
    COMMAND equilorien-cli export-document plan ${FIXTURES}/plan-valid.json
            ${CMAKE_CURRENT_BINARY_DIR}/plan-export.json --json)
add_test(NAME cli_import_rejects_unsupported_schema
    COMMAND equilorien-cli import-document profile ${FIXTURES}/profile-unsupported-schema.json)
set_tests_properties(cli_import_rejects_unsupported_schema PROPERTIES WILL_FAIL TRUE)

# Transfer preparation needs a database, created in order.
add_test(NAME cli_transfer_clean
    COMMAND ${CMAKE_COMMAND} -E rm -f ${CMAKE_CURRENT_BINARY_DIR}/transfer-source.db
            ${CMAKE_CURRENT_BINARY_DIR}/transfer-copy.db)
add_test(NAME cli_transfer_create
    COMMAND equilorien-cli create-database ${CMAKE_CURRENT_BINARY_DIR}/transfer-source.db)
add_test(NAME cli_transfer_prepare
    COMMAND equilorien-cli prepare-transfer ${CMAKE_CURRENT_BINARY_DIR}/transfer-source.db
            ${CMAKE_CURRENT_BINARY_DIR}/transfer-copy.db --json)
set_tests_properties(cli_transfer_create PROPERTIES DEPENDS cli_transfer_clean)
set_tests_properties(cli_transfer_prepare PROPERTIES DEPENDS cli_transfer_create)
