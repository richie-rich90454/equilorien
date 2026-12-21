#!/usr/bin/env python3
"""Equilorien requirements certification.

Validates docs/requirements/ledger.json against PLAN.md and
docs/demos/coverage.json. Exits non-zero on any real gap.

Usage:
    python scripts/certify/certify.py [--repo-root DIR] [--ledger FILE]
        [--spec FILE] [--coverage FILE] [--json]

Exit codes:
    0  certification passed
    1  certification failed (findings were reported)
    2  usage error
"""

from __future__ import annotations

import argparse
import hashlib
import json
import re
import sys
from dataclasses import dataclass
from pathlib import Path

SUPPORTED_LEDGER_SCHEMA_VERSIONS = {1}
DISPOSITIONS = {"complete", "partial", "missing", "externally_blocked", "not_applicable"}
OPTIONALITY = {"must", "should", "may"}
COVERAGE_FIELDS = (
    "id",
    "specificationRef",
    "video",
    "chapter",
    "startSeconds",
    "endSeconds",
    "scenario",
    "expectedBehavior",
    "evidence",
    "verified",
)
SECTION_HEADING = re.compile(r"^#+\s+\*\*(\d+(?:\.\d+)*)\.", re.MULTILINE)


@dataclass(frozen=True)
class Finding:
    code: str
    subject: str
    detail: str

    def as_dict(self) -> dict:
        return {"code": self.code, "subject": self.subject, "detail": self.detail}

    def line(self) -> str:
        if self.subject:
            return f"[{self.code}] {self.subject}: {self.detail}"
        return f"[{self.code}] {self.detail}"


def read_text(path: Path) -> str:
    return path.read_text(encoding="utf-8", errors="replace")


def normalize(value: str) -> str:
    return re.sub(r"\s+", " ", value).strip()


def parse_sections(spec_text: str) -> dict[str, tuple[int, int]]:
    """Map section id -> (start offset, end offset) of its text."""
    matches = list(SECTION_HEADING.finditer(spec_text))
    sections: dict[str, tuple[int, int]] = {}
    for index, match in enumerate(matches):
        start = match.start()
        end = matches[index + 1].start() if index + 1 < len(matches) else len(spec_text)
        # The first heading wins if a section id is repeated.
        sections.setdefault(match.group(1), (start, end))
    return sections


class Certifier:
    def __init__(self, root: Path, ledger_path: Path, spec_path: Path, coverage_path: Path) -> None:
        self.root = root.resolve()
        self.ledger_path = self._resolve(ledger_path)
        self.spec_path = self._resolve(spec_path)
        self.coverage_path = self._resolve(coverage_path)
        self.findings: list[Finding] = []
        self.requirements: list[dict] = []
        self.coverage_features: list[dict] = []
        self.coverage_loaded = False
        self.sections: dict[str, tuple[int, int]] = {}
        self.spec_text = ""

    def _resolve(self, path: Path) -> Path:
        return path if path.is_absolute() else (self.root / path)

    def _fail(self, code: str, subject: str, detail: str) -> None:
        finding = Finding(code, subject, detail)
        if finding not in self.findings:
            self.findings.append(finding)

    def _rel(self, path: Path) -> str:
        try:
            return path.resolve().relative_to(self.root).as_posix()
        except ValueError:
            return path.as_posix()

    def _existing(self, reference: str) -> Path | None:
        candidate = (self.root / reference).resolve()
        if candidate.exists():
            return candidate
        return None

    # -- specification -------------------------------------------------
    def load_specification(self) -> None:
        if not self.spec_path.is_file():
            self._fail("SPEC_FILE_MISSING", "", f"specification file not found: {self._rel(self.spec_path)}")
            return
        self.spec_text = read_text(self.spec_path)
        self.sections = parse_sections(self.spec_text)

    def specification_digest(self) -> str:
        if not self.spec_path.is_file():
            return ""
        return hashlib.sha256(self.spec_path.read_bytes()).hexdigest()

    def check_specification_hash(self, ledger: dict) -> None:
        spec = ledger.get("specification")
        if not isinstance(spec, dict):
            self._fail("LEDGER_SCHEMA", "specification", "missing specification block with path and sha256")
            return
        recorded = spec.get("sha256")
        if not isinstance(recorded, str) or not re.fullmatch(r"[0-9a-f]{64}", recorded):
            self._fail("LEDGER_SCHEMA", "specification", "specification.sha256 must be a lowercase sha256 hex digest")
            return
        actual = self.specification_digest()
        if actual and recorded != actual:
            self._fail(
                "SPEC_HASH_MISMATCH",
                self._rel(self.spec_path),
                "PLAN.md changed since the ledger recorded its hash "
                f"(recorded {recorded[:12]}..., actual {actual[:12]}...); update traceability first",
            )
        recorded_path = spec.get("path")
        if recorded_path is not None and not isinstance(recorded_path, str):
            self._fail("LEDGER_SCHEMA", "specification", "specification.path must be a string")

    # -- ledger --------------------------------------------------------
    def load_ledger(self) -> dict | None:
        if not self.ledger_path.is_file():
            self._fail("LEDGER_FILE_MISSING", "", f"ledger not found: {self._rel(self.ledger_path)}")
            return None
        try:
            ledger = json.loads(read_text(self.ledger_path))
        except json.JSONDecodeError as error:
            self._fail("LEDGER_MALFORMED", "", f"{self._rel(self.ledger_path)}: {error}")
            return None
        if not isinstance(ledger, dict):
            self._fail("LEDGER_MALFORMED", "", "ledger root must be a JSON object")
            return None
        version = ledger.get("schema_version")
        if version not in SUPPORTED_LEDGER_SCHEMA_VERSIONS:
            self._fail(
                "LEDGER_SCHEMA", "schema_version", f"unsupported schema version {version!r}"
            )
        requirements = ledger.get("requirements")
        if not isinstance(requirements, list) or not requirements:
            self._fail("LEDGER_SCHEMA", "requirements", "requirements must be a non-empty list")
            return ledger
        self.requirements = [item for item in requirements if isinstance(item, dict)]
        if len(self.requirements) != len(requirements):
            self._fail("LEDGER_SCHEMA", "requirements", "every requirement must be a JSON object")
        return ledger

    def check_requirements(self) -> None:
        seen: set[str] = set()
        for index, requirement in enumerate(self.requirements):
            self._check_requirement(index, requirement, seen)

    def _check_requirement(self, index: int, requirement: dict, seen: set[str]) -> None:
        identifier = requirement.get("id")
        if not isinstance(identifier, str) or not identifier.strip():
            self._fail("LEDGER_SCHEMA", f"requirements[{index}]", "missing stable id")
            subject = f"requirements[{index}]"
        else:
            subject = identifier
            if identifier in seen:
                self._fail("DUPLICATE_ID", subject, "requirement id is not unique")
            seen.add(identifier)

        self._check_source(subject, requirement)

        optionality = requirement.get("optionality", "must")
        if optionality not in OPTIONALITY:
            self._fail("LEDGER_SCHEMA", subject, f"optionality must be one of {sorted(OPTIONALITY)}")

        implementation = requirement.get("implementation", [])
        if not isinstance(implementation, list) or not all(isinstance(item, str) for item in implementation):
            self._fail("LEDGER_SCHEMA", subject, "implementation must be a list of paths")
        else:
            for reference in implementation:
                if self._existing(reference) is None:
                    self._fail("EVIDENCE_FILE_MISSING", subject, f"implementation path does not exist: {reference}")

        evidence = requirement.get("evidence")
        if not isinstance(evidence, dict):
            self._fail("LEDGER_SCHEMA", subject, "evidence must be an object")
            evidence = {}
        automated = self._check_automated(subject, evidence.get("automated", []))
        audit = self._check_audit(subject, evidence.get("audit", []))
        demonstration = self._check_declared_demonstrations(subject, evidence.get("demonstration", []))

        self._check_claims(subject, requirement.get("claims", []))

        disposition = requirement.get("disposition")
        if disposition not in DISPOSITIONS:
            self._fail("UNCLASSIFIED", subject, f"disposition is {disposition!r}; classify the requirement")
            return

        limitations = requirement.get("limitations", "")
        if not isinstance(limitations, str):
            self._fail("LEDGER_SCHEMA", subject, "limitations must be a string")
            limitations = ""

        ui_facing = bool(requirement.get("ui_entry_points")) or requirement.get("demonstration_required") is True

        if disposition in {"partial", "missing"}:
            reason = limitations or "no limitation was recorded"
            self._fail("INCOMPLETE", subject, f"{disposition}: {reason}")
        elif disposition == "not_applicable":
            if optionality != "may":
                self._fail(
                    "NOT_APPLICABLE_NOT_OPTIONAL",
                    subject,
                    f"not_applicable is only permitted for optional ('may') requirements, not {optionality!r}",
                )
            if not limitations:
                self._fail("NOT_APPLICABLE_NO_REASON", subject, "not_applicable requires a recorded reason in limitations")
        elif disposition == "externally_blocked":
            self._check_blocked(subject, requirement)
        elif disposition == "complete":
            if not automated and not audit:
                self._fail(
                    "NO_EVIDENCE",
                    subject,
                    "complete requires automated or independent audit evidence",
                )

        if ui_facing:
            self._check_ui_demonstration(subject, demonstration)

    def _check_source(self, subject: str, requirement: dict) -> None:
        source = requirement.get("source")
        if not isinstance(source, dict):
            self._fail("LEDGER_SCHEMA", subject, "source must be an object")
            return
        reference = source.get("reference")
        if not isinstance(reference, str) or not reference.strip():
            self._fail("LEDGER_SCHEMA", subject, "source.reference is required")
        sections = source.get("sections")
        if not isinstance(sections, list) or not sections or not all(isinstance(item, str) for item in sections):
            self._fail("LEDGER_SCHEMA", subject, "source.sections must be a non-empty list of section ids")
            sections = []
        quote = source.get("quote")
        paraphrase = source.get("paraphrase")
        if not quote and not paraphrase:
            self._fail("LEDGER_SCHEMA", subject, "source requires a quote or a paraphrase")
        for section in sections:
            if section not in self.sections:
                self._fail("SPEC_SECTION_UNKNOWN", subject, f"PLAN.md has no section §{section}")
        if quote and sections:
            available = normalize(
                " ".join(self.spec_text[self.sections[section][0] : self.sections[section][1]] for section in sections if section in self.sections)
            )
            if normalize(quote) not in available:
                self._fail("SPEC_QUOTE_MISSING", subject, "quoted source text is not present in the referenced section")

    def _check_automated(self, subject: str, automated: object) -> bool:
        if not isinstance(automated, list):
            self._fail("LEDGER_SCHEMA", subject, "evidence.automated must be a list")
            return False
        found = False
        for item in automated:
            if not isinstance(item, dict) or not isinstance(item.get("file"), str):
                self._fail("LEDGER_SCHEMA", subject, "each automated evidence item needs a file")
                continue
            path = self._existing(item["file"])
            if path is None:
                self._fail("EVIDENCE_FILE_MISSING", subject, f"test evidence file does not exist: {item['file']}")
                continue
            if path.is_dir():
                sources = sorted(p for p in path.rglob("*.cpp"))
                if not sources:
                    self._fail(
                        "EVIDENCE_FILE_MISSING",
                        subject,
                        f"test evidence directory contains no test sources: {item['file']}",
                    )
                    continue
                found = True
                test = item.get("test")
                if test is not None:
                    if not isinstance(test, str) or not test.strip():
                        self._fail("LEDGER_SCHEMA", subject, f"{item['file']}: test must be a non-empty string")
                    elif not any(test in read_text(source) for source in sources):
                        self._fail(
                            "EVIDENCE_TEST_NAME_MISSING",
                            subject,
                            f"test name {test!r} not found under {item['file']}",
                        )
                continue
            found = True
            test = item.get("test")
            if test is not None:
                if not isinstance(test, str) or not test.strip():
                    self._fail("LEDGER_SCHEMA", subject, f"{item['file']}: test must be a non-empty string")
                elif test not in read_text(path):
                    self._fail(
                        "EVIDENCE_TEST_NAME_MISSING",
                        subject,
                        f"test name {test!r} not found in {item['file']}",
                    )
        return found

    def _check_audit(self, subject: str, audit: object) -> bool:
        if not isinstance(audit, list):
            self._fail("LEDGER_SCHEMA", subject, "evidence.audit must be a list")
            return False
        found = False
        for item in audit:
            if not isinstance(item, dict) or not isinstance(item.get("document"), str):
                self._fail("LEDGER_SCHEMA", subject, "each audit evidence item needs a document")
                continue
            path = self._existing(item["document"])
            if path is None or not path.is_file():
                self._fail("EVIDENCE_FILE_MISSING", subject, f"audit document does not exist: {item['document']}")
                continue
            found = True
            reference = item.get("reference")
            if not isinstance(reference, str) or not reference.strip():
                self._fail("LEDGER_SCHEMA", subject, f"{item['document']}: audit reference is required")
            elif reference not in read_text(path):
                self._fail(
                    "EVIDENCE_AUDIT_REF_MISSING",
                    subject,
                    f"audit reference {reference!r} not found in {item['document']}",
                )
        return found

    def _check_declared_demonstrations(self, subject: str, demonstration: object) -> list[str]:
        if not isinstance(demonstration, list) or not all(isinstance(item, str) for item in demonstration):
            self._fail("LEDGER_SCHEMA", subject, "evidence.demonstration must be a list of feature ids")
            return []
        return demonstration

    def _check_claims(self, subject: str, claims: object) -> None:
        if not isinstance(claims, list):
            self._fail("LEDGER_SCHEMA", subject, "claims must be a list")
            return
        for index, claim in enumerate(claims):
            if not isinstance(claim, dict) or not isinstance(claim.get("statement"), str):
                self._fail("LEDGER_SCHEMA", subject, f"claims[{index}] needs a statement")
                continue
            evidence = claim.get("evidence")
            if not isinstance(evidence, dict) or not isinstance(evidence.get("file"), str):
                self._fail("CLAIM_NO_EVIDENCE", subject, f"claim {claim['statement']!r} has no evidence reference")
                continue
            path = self._existing(evidence["file"])
            if path is None or not path.is_file():
                self._fail("CLAIM_NO_EVIDENCE", subject, f"claim evidence file does not exist: {evidence['file']}")
                continue
            reference = evidence.get("reference")
            if not isinstance(reference, str) or not reference.strip():
                self._fail("CLAIM_NO_EVIDENCE", subject, f"claim {claim['statement']!r} has no evidence reference")
            elif reference not in read_text(path):
                self._fail(
                    "CLAIM_NO_EVIDENCE",
                    subject,
                    f"claim evidence {reference!r} not found in {evidence['file']}",
                )

    def _check_blocked(self, subject: str, requirement: dict) -> None:
        blocked = requirement.get("blocked")
        if not isinstance(blocked, dict):
            self._fail("BLOCKED_NO_REASON", subject, "externally_blocked requires a blocked object")
            self._fail("BLOCKED_NO_PROTOCOL", subject, "externally_blocked requires an executable verification protocol")
            return
        reason = blocked.get("reason")
        if not isinstance(reason, str) or not reason.strip():
            self._fail("BLOCKED_NO_REASON", subject, "blocked.reason is required")
        environment = blocked.get("environment")
        if not isinstance(environment, str) or not environment.strip():
            self._fail("BLOCKED_NO_ENVIRONMENT", subject, "blocked.environment must state where verification is possible")
        protocol = blocked.get("verification_protocol")
        if not isinstance(protocol, list) or not protocol:
            self._fail("BLOCKED_NO_PROTOCOL", subject, "blocked.verification_protocol must be a non-empty list")
            return
        for index, step in enumerate(protocol):
            if not isinstance(step, str) or not step.strip():
                self._fail("BLOCKED_NO_PROTOCOL", subject, f"verification_protocol[{index}] is not an executable step")

    # -- demonstration coverage ---------------------------------------
    def load_coverage(self) -> None:
        if not self.coverage_path.is_file():
            self._fail(
                "COVERAGE_FILE_MISSING",
                "",
                f"demonstration coverage not found: {self._rel(self.coverage_path)}",
            )
            return
        try:
            coverage = json.loads(read_text(self.coverage_path))
        except json.JSONDecodeError as error:
            self._fail("COVERAGE_MALFORMED", "", f"{self._rel(self.coverage_path)}: {error}")
            return
        features = coverage.get("features") if isinstance(coverage, dict) else None
        if not isinstance(features, list):
            self._fail("COVERAGE_MALFORMED", "", "coverage must contain a features list")
            return
        self.coverage_loaded = True
        self.coverage_features = [feature for feature in features if isinstance(feature, dict)]
        if len(self.coverage_features) != len(features):
            self._fail("COVERAGE_MALFORMED", "", "every coverage feature must be an object")
        self._check_coverage_features()

    def _check_coverage_features(self) -> None:
        seen: set[str] = set()
        for index, feature in enumerate(self.coverage_features):
            identifier = feature.get("id")
            subject = identifier if isinstance(identifier, str) and identifier else f"coverage.features[{index}]"
            if not isinstance(identifier, str) or not identifier.strip():
                self._fail("COVERAGE_MALFORMED", subject, "feature id is required")
            elif identifier in seen:
                self._fail("COVERAGE_DUPLICATE_ID", subject, "feature id is not unique")
            else:
                seen.add(identifier)
            for field_name in COVERAGE_FIELDS:
                if field_name not in feature:
                    self._fail("DEMO_FIELD_MISSING", subject, f"required coverage field missing: {field_name}")
            for field_name in ("chapter", "scenario", "expectedBehavior", "specificationRef"):
                if field_name in feature and (not isinstance(feature[field_name], str) or not feature[field_name].strip()):
                    self._fail("COVERAGE_MALFORMED", subject, f"{field_name} must be a non-empty string")
            if feature.get("verified") is not True:
                self._fail("DEMO_UNVERIFIED", subject, "demonstration feature is not verified")
            video = feature.get("video")
            if isinstance(video, str):
                path = self._existing(video)
                if path is None or not path.is_file():
                    self._fail("DEMO_VIDEO_MISSING", subject, f"video does not exist: {video}")
            else:
                self._fail("COVERAGE_MALFORMED", subject, "video must be a path string")
            start = feature.get("startSeconds")
            end = feature.get("endSeconds")
            if not isinstance(start, (int, float)) or isinstance(start, bool) or not isinstance(end, (int, float)) or isinstance(end, bool):
                self._fail("COVERAGE_MALFORMED", subject, "startSeconds and endSeconds must be numbers")
            elif start < 0 or end <= start:
                self._fail("DEMO_BAD_TIME_RANGE", subject, f"invalid time range {start}..{end}")
            evidence = feature.get("evidence")
            if not isinstance(evidence, list) or not evidence:
                self._fail("DEMO_EVIDENCE_MISSING", subject, "evidence must be a non-empty list of paths")
            else:
                for item in evidence:
                    if not isinstance(item, str) or self._existing(item) is None:
                        self._fail("DEMO_EVIDENCE_MISSING", subject, f"evidence path does not exist: {item!r}")
            specification_ref = feature.get("specificationRef")
            if isinstance(specification_ref, str) and specification_ref.strip():
                if not self._resolve_spec_reference(specification_ref):
                    self._fail(
                        "DEMO_UNKNOWN_SPEC_REF",
                        subject,
                        f"specificationRef {specification_ref!r} matches no ledger requirement",
                    )

    def _resolve_spec_reference(self, reference: str) -> list[str]:
        cleaned = reference.strip()
        cleaned = re.sub(r"^PLAN\.md\s*", "", cleaned, flags=re.IGNORECASE)
        cleaned = cleaned.lstrip("§").strip()
        by_id = {requirement.get("id"): requirement for requirement in self.requirements}
        if cleaned in by_id:
            return [cleaned]
        matches: list[str] = []
        for requirement in self.requirements:
            source = requirement.get("source")
            sections = source.get("sections", []) if isinstance(source, dict) else []
            if cleaned in sections:
                matches.append(requirement.get("id", ""))
        return matches

    def _check_ui_demonstration(self, subject: str, declared: list[str]) -> None:
        verified: set[str] = set()
        for feature in self.coverage_features:
            if feature.get("verified") is True and isinstance(feature.get("id"), str):
                verified.add(feature["id"])
        for feature_id in declared:
            if not any(feature.get("id") == feature_id for feature in self.coverage_features):
                self._fail("EVIDENCE_DEMO_UNKNOWN", subject, f"demonstration feature does not exist: {feature_id}")
            elif feature_id not in verified:
                self._fail("DEMO_UNVERIFIED", subject, f"demonstration feature is not verified: {feature_id}")
        if not self.coverage_loaded:
            self._fail("DEMO_MISSING_FOR_UI", subject, "user-facing capability has no demonstration coverage (coverage file missing)")
            return
        for feature in self.coverage_features:
            if feature.get("verified") is not True:
                continue
            reference = feature.get("specificationRef")
            if isinstance(reference, str) and subject in self._resolve_spec_reference(reference):
                return
        self._fail("DEMO_MISSING_FOR_UI", subject, "user-facing capability has no verified demonstration feature")

    # -- driver --------------------------------------------------------
    def run(self) -> list[Finding]:
        self.load_specification()
        ledger = self.load_ledger()
        if ledger is not None:
            self.check_specification_hash(ledger)
            self.load_coverage()
            self.check_requirements()
        unique = sorted(set(self.findings), key=lambda item: (item.code, item.subject, item.detail))
        return unique


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description="Certify Equilorien requirements against PLAN.md.")
    parser.add_argument("--repo-root", type=Path, default=Path(__file__).resolve().parents[2])
    parser.add_argument("--ledger", type=Path, default=Path("docs/requirements/ledger.json"))
    parser.add_argument("--spec", type=Path, default=Path("PLAN.md"))
    parser.add_argument("--coverage", type=Path, default=Path("docs/demos/coverage.json"))
    parser.add_argument("--json", action="store_true", help="emit machine-readable output")
    return parser


def main(argv: list[str] | None = None) -> int:
    arguments = build_parser().parse_args(argv)
    root = arguments.repo_root
    if not root.is_dir():
        print(f"error: repository root is not a directory: {root}", file=sys.stderr)
        return 2
    certifier = Certifier(root, arguments.ledger, arguments.spec, arguments.coverage)
    findings = certifier.run()
    passed = not findings
    if arguments.json:
        payload = {
            "passed": passed,
            "specification": {
                "path": certifier._rel(certifier.spec_path),
                "sha256": certifier.specification_digest(),
            },
            "counts": {
                "requirements": len(certifier.requirements),
                "coverage_features": len(certifier.coverage_features),
                "findings": len(findings),
            },
            "findings": [finding.as_dict() for finding in findings],
        }
        print(json.dumps(payload, indent=2, sort_keys=True))
    else:
        print("Equilorien requirements certification")
        print(f"  specification: {certifier._rel(certifier.spec_path)} sha256 {certifier.specification_digest() or 'unavailable'}")
        print(f"  ledger:        {certifier._rel(certifier.ledger_path)} ({len(certifier.requirements)} requirements)")
        coverage_state = f"{len(certifier.coverage_features)} features" if certifier.coverage_loaded else "not loaded"
        print(f"  coverage:      {certifier._rel(certifier.coverage_path)} ({coverage_state})")
        if findings:
            print(f"  result:        FAIL ({len(findings)} findings)")
            for finding in findings:
                print(f"    {finding.line()}")
        else:
            print("  result:        PASS")
    return 0 if passed else 1


if __name__ == "__main__":
    sys.exit(main())
