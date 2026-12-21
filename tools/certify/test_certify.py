#!/usr/bin/env python3
"""Self-tests for the Equilorien requirements certifier.

Each test copies the fixture repository to a temporary directory, mutates one
thing, and asserts that the expected failure mode is reported. The unmodified
fixture must certify cleanly.
"""

from __future__ import annotations

import hashlib
import json
import shutil
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts" / "certify"))

import certify  # noqa: E402

FIXTURES = Path(__file__).resolve().parent / "fixtures" / "base"
LEDGER = Path("docs/requirements/ledger.json")
COVERAGE = Path("docs/demos/coverage.json")


class CertifierTests(unittest.TestCase):
    def setUp(self) -> None:
        self._temporary = tempfile.TemporaryDirectory()
        self.root = Path(self._temporary.name) / "repo"
        shutil.copytree(FIXTURES, self.root)
        self.ledger = self.load(LEDGER)
        self.ledger["specification"]["sha256"] = hashlib.sha256((self.root / "PLAN.md").read_bytes()).hexdigest()
        self.save(LEDGER, self.ledger)

    def tearDown(self) -> None:
        self._temporary.cleanup()

    def load(self, relative: Path) -> dict:
        return json.loads((self.root / relative).read_text(encoding="utf-8"))

    def save(self, relative: Path, document: dict) -> None:
        (self.root / relative).write_text(json.dumps(document, indent=2), encoding="utf-8")

    def requirement(self, identifier: str = "PLAN-1") -> dict:
        for item in self.ledger["requirements"]:
            if item["id"] == identifier:
                return item
        raise AssertionError(f"fixture requirement {identifier} not found")

    def run_certifier(self) -> list[certify.Finding]:
        certifier = certify.Certifier(self.root, LEDGER, Path("PLAN.md"), COVERAGE)
        return certifier.run()

    def codes(self) -> set[str]:
        return {finding.code for finding in self.run_certifier()}

    def assert_fails_with(self, code: str) -> None:
        codes = self.codes()
        self.assertIn(code, codes, f"expected {code}, got {sorted(codes)}")

    # -- positive cases -------------------------------------------------
    def test_valid_ledger_passes(self) -> None:
        self.assertEqual(self.run_certifier(), [])

    def test_externally_blocked_with_protocol_passes(self) -> None:
        requirement = self.requirement()
        requirement["disposition"] = "externally_blocked"
        requirement["evidence"] = {"automated": [], "audit": [], "demonstration": ["demo.alpha"]}
        requirement["blocked"] = {
            "reason": "The Alpha environment is not available on this machine.",
            "environment": "A machine with the Alpha environment.",
            "verification_protocol": ["Run the Alpha screen and record the result."],
        }
        self.save(LEDGER, self.ledger)
        self.assertEqual(self.run_certifier(), [])

    def test_optional_not_applicable_passes(self) -> None:
        requirement = self.requirement()
        requirement["optionality"] = "may"
        requirement["disposition"] = "not_applicable"
        requirement["limitations"] = "Explicitly optional in the fixture specification."
        self.save(LEDGER, self.ledger)
        self.assertEqual(self.run_certifier(), [])

    # -- failure modes --------------------------------------------------
    def test_unclassified_requirement_fails(self) -> None:
        self.requirement()["disposition"] = "unclassified"
        self.save(LEDGER, self.ledger)
        self.assert_fails_with("UNCLASSIFIED")

    def test_incomplete_requirement_fails(self) -> None:
        for disposition in ("partial", "missing"):
            with self.subTest(disposition=disposition):
                self.ledger = self.load(LEDGER)
                self.requirement()["disposition"] = disposition
                self.requirement()["limitations"] = "Not finished yet."
                self.save(LEDGER, self.ledger)
                self.assert_fails_with("INCOMPLETE")

    def test_missing_implementation_file_fails(self) -> None:
        self.requirement()["implementation"].append("src/does-not-exist.cpp")
        self.save(LEDGER, self.ledger)
        self.assert_fails_with("EVIDENCE_FILE_MISSING")

    def test_missing_test_name_fails(self) -> None:
        self.requirement()["evidence"]["automated"][0]["test"] = "does_not_exist"
        self.save(LEDGER, self.ledger)
        self.assert_fails_with("EVIDENCE_TEST_NAME_MISSING")

    def test_missing_audit_reference_fails(self) -> None:
        self.requirement("PLAN-1.1")["evidence"]["audit"][0]["reference"] = "§9"
        self.save(LEDGER, self.ledger)
        self.assert_fails_with("EVIDENCE_AUDIT_REF_MISSING")

    def test_unknown_section_fails(self) -> None:
        self.requirement()["source"]["sections"] = ["99.9"]
        self.save(LEDGER, self.ledger)
        self.assert_fails_with("SPEC_SECTION_UNKNOWN")

    def test_specification_change_fails(self) -> None:
        with (self.root / "PLAN.md").open("a", encoding="utf-8") as handle:
            handle.write("\nAn unrecorded change.\n")
        self.assert_fails_with("SPEC_HASH_MISMATCH")

    def test_claim_without_evidence_fails(self) -> None:
        self.requirement()["claims"] = [{"statement": "The tests pass."}]
        self.save(LEDGER, self.ledger)
        self.assert_fails_with("CLAIM_NO_EVIDENCE")

    def test_duplicate_id_fails(self) -> None:
        self.ledger["requirements"].append(dict(self.requirement()))
        self.save(LEDGER, self.ledger)
        self.assert_fails_with("DUPLICATE_ID")

    def test_not_applicable_for_mandatory_requirement_fails(self) -> None:
        requirement = self.requirement()
        requirement["disposition"] = "not_applicable"
        requirement["limitations"] = "Skipped."
        self.save(LEDGER, self.ledger)
        self.assert_fails_with("NOT_APPLICABLE_NOT_OPTIONAL")

    def test_externally_blocked_without_protocol_fails(self) -> None:
        requirement = self.requirement()
        requirement["disposition"] = "externally_blocked"
        requirement["blocked"] = {"reason": "No hardware."}
        self.save(LEDGER, self.ledger)
        self.assert_fails_with("BLOCKED_NO_PROTOCOL")

    def test_missing_coverage_file_fails(self) -> None:
        (self.root / COVERAGE).unlink()
        self.assert_fails_with("COVERAGE_FILE_MISSING")
        self.assert_fails_with("DEMO_MISSING_FOR_UI")

    def test_unverified_demonstration_fails(self) -> None:
        coverage = self.load(COVERAGE)
        coverage["features"][0]["verified"] = False
        self.save(COVERAGE, coverage)
        self.assert_fails_with("DEMO_UNVERIFIED")
        self.assert_fails_with("DEMO_MISSING_FOR_UI")

    def test_missing_demonstration_for_ui_fails(self) -> None:
        coverage = self.load(COVERAGE)
        coverage["features"] = []
        self.save(COVERAGE, coverage)
        self.requirement()["evidence"]["demonstration"] = []
        self.save(LEDGER, self.ledger)
        self.assert_fails_with("DEMO_MISSING_FOR_UI")

    def test_unknown_specification_reference_in_coverage_fails(self) -> None:
        coverage = self.load(COVERAGE)
        coverage["features"][0]["specificationRef"] = "PLAN-404"
        self.save(COVERAGE, coverage)
        self.assert_fails_with("DEMO_UNKNOWN_SPEC_REF")


if __name__ == "__main__":
    unittest.main()
