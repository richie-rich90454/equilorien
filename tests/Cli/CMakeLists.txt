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

# ICS identity: a repeated import reconciles by UID/SEQUENCE instead of
# duplicating by title and interval.
add_test(NAME cli_ics_identity_clean
    COMMAND ${CMAKE_COMMAND} -E rm -f ${CMAKE_CURRENT_BINARY_DIR}/identity.db)
add_test(NAME cli_ics_identity_create
    COMMAND equilorien-cli create-database ${CMAKE_CURRENT_BINARY_DIR}/identity.db)
set_tests_properties(cli_ics_identity_create PROPERTIES DEPENDS cli_ics_identity_clean)
add_test(NAME cli_ics_identity_first_import
    COMMAND equilorien-cli import-ics ${FIXTURES}/identity-v1.ics ${CMAKE_CURRENT_BINARY_DIR}/identity.db)
set_tests_properties(cli_ics_identity_first_import PROPERTIES
    DEPENDS cli_ics_identity_create
    PASS_REGULAR_EXPRESSION "created=1")
add_test(NAME cli_ics_identity_reimport
    COMMAND equilorien-cli import-ics ${FIXTURES}/identity-v1.ics ${CMAKE_CURRENT_BINARY_DIR}/identity.db)
set_tests_properties(cli_ics_identity_reimport PROPERTIES
    DEPENDS cli_ics_identity_first_import
    PASS_REGULAR_EXPRESSION "created=0 updated=0 .*skipped=1")
add_test(NAME cli_ics_identity_modified
    COMMAND equilorien-cli import-ics ${FIXTURES}/identity-v2.ics ${CMAKE_CURRENT_BINARY_DIR}/identity.db)
set_tests_properties(cli_ics_identity_modified PROPERTIES
    DEPENDS cli_ics_identity_reimport
    PASS_REGULAR_EXPRESSION "updated=1")
add_test(NAME cli_ics_identity_unrelated_same_title
    COMMAND equilorien-cli import-ics ${FIXTURES}/identity-unrelated.ics ${CMAKE_CURRENT_BINARY_DIR}/identity.db)
set_tests_properties(cli_ics_identity_unrelated_same_title PROPERTIES
    DEPENDS cli_ics_identity_modified
    PASS_REGULAR_EXPRESSION "created=1")

# Attachments and the portable export package.
add_test(NAME cli_attachments_check_empty
    COMMAND equilorien-cli attachments-check ${CMAKE_CURRENT_BINARY_DIR}/transfer-source.db)
set_tests_properties(cli_attachments_check_empty PROPERTIES
    DEPENDS cli_transfer_create
    PASS_REGULAR_EXPRESSION "attachments=0 external=0 embedded=0 missing=0")
add_test(NAME cli_export_package_clean
    COMMAND ${CMAKE_COMMAND} -E rm -rf ${CMAKE_CURRENT_BINARY_DIR}/package)
add_test(NAME cli_export_package
    COMMAND equilorien-cli export-package ${CMAKE_CURRENT_BINARY_DIR}/transfer-source.db
            ${CMAKE_CURRENT_BINARY_DIR}/package)
set_tests_properties(cli_export_package PROPERTIES
    DEPENDS "cli_transfer_create;cli_export_package_clean"
    PASS_REGULAR_EXPRESSION "attachments=0 missing=0")

# CSV record interoperability and document-to-workspace mapping.
set(RECORDS_DB ${CMAKE_CURRENT_BINARY_DIR}/records.db)
add_test(NAME cli_records_clean COMMAND ${CMAKE_COMMAND} -E rm -f ${RECORDS_DB}
    ${CMAKE_CURRENT_BINARY_DIR}/responsibilities-export.csv
    ${CMAKE_CURRENT_BINARY_DIR}/scenario-export.json)
add_test(NAME cli_records_create COMMAND equilorien-cli create-database ${RECORDS_DB})
set_tests_properties(cli_records_create PROPERTIES DEPENDS cli_records_clean)
add_test(NAME cli_records_import_responsibilities
    COMMAND equilorien-cli import-csv responsibility ${FIXTURES}/records-responsibilities.csv ${RECORDS_DB})
set_tests_properties(cli_records_import_responsibilities PROPERTIES
    DEPENDS cli_records_create
    PASS_REGULAR_EXPRESSION "imported=1")
add_test(NAME cli_records_import_responsibilities_again
    COMMAND equilorien-cli import-csv responsibility ${FIXTURES}/records-responsibilities.csv ${RECORDS_DB})
set_tests_properties(cli_records_import_responsibilities_again PROPERTIES
    DEPENDS cli_records_import_responsibilities
    PASS_REGULAR_EXPRESSION "skipped=1")
add_test(NAME cli_records_import_participants
    COMMAND equilorien-cli import-csv participant ${FIXTURES}/records-participants.csv ${RECORDS_DB})
set_tests_properties(cli_records_import_participants PROPERTIES
    DEPENDS cli_records_import_responsibilities_again
    PASS_REGULAR_EXPRESSION "imported=1")
add_test(NAME cli_records_import_availability
    COMMAND equilorien-cli import-csv availability ${FIXTURES}/records-availability.csv ${RECORDS_DB})
set_tests_properties(cli_records_import_availability PROPERTIES
    DEPENDS cli_records_import_participants
    PASS_REGULAR_EXPRESSION "imported=1")
add_test(NAME cli_records_export_responsibilities
    COMMAND equilorien-cli export-csv responsibility ${RECORDS_DB}
            ${CMAKE_CURRENT_BINARY_DIR}/responsibilities-export.csv)
set_tests_properties(cli_records_export_responsibilities PROPERTIES
    DEPENDS cli_records_import_availability
    PASS_REGULAR_EXPRESSION "records=1")

add_test(NAME cli_document_workspace_db
    COMMAND equilorien-cli import-document workspace ${FIXTURES}/workspace-example.json --database ${RECORDS_DB})
set_tests_properties(cli_document_workspace_db PROPERTIES
    DEPENDS cli_records_export_responsibilities
    PASS_REGULAR_EXPRESSION "applied=yes")
add_test(NAME cli_document_profile_db
    COMMAND equilorien-cli import-document profile ${FIXTURES}/profile-example.json --database ${RECORDS_DB})
set_tests_properties(cli_document_profile_db PROPERTIES
    DEPENDS cli_document_workspace_db
    PASS_REGULAR_EXPRESSION "applied=yes")
add_test(NAME cli_document_scenario_db
    COMMAND equilorien-cli import-document scenario ${FIXTURES}/scenario-example.json --database ${RECORDS_DB}
            --id 33333333-3333-4333-8333-333333333333)
set_tests_properties(cli_document_scenario_db PROPERTIES
    DEPENDS cli_document_profile_db
    PASS_REGULAR_EXPRESSION "applied=yes")
add_test(NAME cli_document_scenario_export
    COMMAND equilorien-cli export-scenario ${RECORDS_DB} 33333333-3333-4333-8333-333333333333
            ${CMAKE_CURRENT_BINARY_DIR}/scenario-export.json)
set_tests_properties(cli_document_scenario_export PROPERTIES
    DEPENDS cli_document_scenario_db
    PASS_REGULAR_EXPRESSION "name=Evening study allocation")
add_test(NAME cli_document_availability_needs_participant
    COMMAND equilorien-cli import-document availability ${FIXTURES}/availability-example.json
            --database ${RECORDS_DB})
set_tests_properties(cli_document_availability_needs_participant PROPERTIES
    DEPENDS cli_document_scenario_export
    WILL_FAIL TRUE)
add_test(NAME cli_document_availability_db
    COMMAND equilorien-cli import-document availability ${FIXTURES}/availability-example.json
            --database ${RECORDS_DB} --participant 11111111-1111-4111-8111-111111111111)
set_tests_properties(cli_document_availability_db PROPERTIES
    DEPENDS cli_document_availability_needs_participant
    PASS_REGULAR_EXPRESSION "applied=yes")
add_test(NAME cli_document_plan_unknown_responsibility
    COMMAND equilorien-cli import-document plan ${FIXTURES}/plan-valid.json --database ${RECORDS_DB})
set_tests_properties(cli_document_plan_unknown_responsibility PROPERTIES
    DEPENDS cli_document_availability_db
    WILL_FAIL TRUE)
add_test(NAME cli_document_plan_db
    COMMAND equilorien-cli import-document plan ${FIXTURES}/plan-mapped.json --database ${RECORDS_DB})
set_tests_properties(cli_document_plan_db PROPERTIES
    DEPENDS cli_document_plan_unknown_responsibility
    PASS_REGULAR_EXPRESSION "applied=yes")

add_test(NAME cli_ics_identity_export
    COMMAND equilorien-cli export-ics ${CMAKE_CURRENT_BINARY_DIR}/identity.db
            ${CMAKE_CURRENT_BINARY_DIR}/identity-export.ics)
set_tests_properties(cli_ics_identity_export PROPERTIES
    DEPENDS cli_ics_identity_unrelated_same_title
    PASS_REGULAR_EXPRESSION "exported=2")
add_test(NAME cli_ics_identity_export_reimport
    COMMAND equilorien-cli import-ics ${CMAKE_CURRENT_BINARY_DIR}/identity-export.ics
            ${CMAKE_CURRENT_BINARY_DIR}/identity.db)
set_tests_properties(cli_ics_identity_export_reimport PROPERTIES
    DEPENDS cli_ics_identity_export
    PASS_REGULAR_EXPRESSION "created=0 updated=0 .*skipped=2")
