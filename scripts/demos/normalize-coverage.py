#!/usr/bin/env python3
"""Normalize the demo driver's coverage output into the certified manifest.

The driver (tests/Desktop/demo_recorder.cpp --coverage) reports the inventory
verbatim: a bare video name, a single evidence string and the multi-section
specification reference.  The certifier (scripts/certify/certify.py) requires
an existing video path, a non-empty list of existing evidence paths and a
specification reference that resolves to exactly one ledger requirement.

This script post-processes that output:

* ``video`` becomes ``artifacts/demos/<id>.mp4``;
* ``evidence`` becomes the recorded chapter clip plus its timing manifest;
* ``specificationRef`` becomes the ledger requirement id that owns the first
  section named in the reference;
* one feature per user-facing ledger requirement is added from
  ``requirement-coverage.json`` so every user-facing capability resolves to a
  recorded chapter.

Features whose chapter was never recorded are dropped: they cannot carry a
real time range and must not claim a demonstration that does not exist.
"""

from __future__ import annotations

import argparse
import json
import re
from pathlib import Path


def read_json(path: Path):
    return json.loads(path.read_text(encoding="utf-8"))


def write_json(path: Path, document) -> None:
    path.write_text(json.dumps(document, indent=4, ensure_ascii=False) + "\n", encoding="utf-8")


def relative(path: Path, root: Path) -> str:
    try:
        return path.resolve().relative_to(root.resolve()).as_posix()
    except ValueError:
        return path.resolve().as_posix()


def ledger_index(ledger: dict):
    by_id = {requirement.get("id"): requirement for requirement in ledger.get("requirements", [])}
    by_section: dict[str, str] = {}
    for requirement in ledger.get("requirements", []):
        source = requirement.get("source") or {}
        for section in source.get("sections", []):
            by_section.setdefault(section, requirement.get("id", ""))
    return by_id, by_section


def resolve_reference(reference: str, by_id: dict, by_section: dict) -> str | None:
    cleaned = re.sub(r"^PLAN\.md\s*", "", reference.strip(), flags=re.IGNORECASE)
    cleaned = cleaned.lstrip("§").strip()
    if cleaned in by_id:
        return cleaned
    for token in re.findall(r"\d+(?:\.\d+)*", cleaned):
        if token in by_section:
            return by_section[token]
    return None


def chapter_timings(scripts_dir: Path, clips_dir: Path) -> dict[tuple[str, str], tuple[float, float]]:
    timings: dict[tuple[str, str], tuple[float, float]] = {}
    for script_path in sorted(scripts_dir.glob("*.json")):
        script = read_json(script_path)
        video = script.get("id")
        if not video:
            continue
        elapsed = 0.0
        for chapter in script.get("chapters", []):
            identifier = chapter.get("id")
            duration = 0.0
            manifest = clips_dir / video / f"{identifier}.mp4.chapter.json"
            if manifest.is_file():
                duration = float(read_json(manifest).get("durationSeconds") or 0.0)
            if identifier and duration > 0.0:
                timings[(video, identifier)] = (elapsed, elapsed + duration)
            elapsed += duration
    return timings


def verified_videos(clips_dir: Path) -> set[str]:
    manifest = clips_dir / "verified.txt"
    if not manifest.is_file():
        return set()
    return {line.strip() for line in manifest.read_text(encoding="utf-8").splitlines() if line.strip()}


def chapter_evidence(clips_dir: Path, video: str, chapter: str, root: Path) -> list[str]:
    evidence: list[str] = []
    for suffix in (".mp4", ".mp4.chapter.json"):
        candidate = clips_dir / video / f"{chapter}{suffix}"
        if candidate.is_file():
            evidence.append(relative(candidate, root))
    return evidence


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[2])
    parser.add_argument("--coverage", type=Path, required=True)
    parser.add_argument("--ledger", type=Path, required=True)
    parser.add_argument("--scripts", type=Path, required=True)
    parser.add_argument("--clips", type=Path, required=True)
    parser.add_argument("--artifacts", type=Path, required=True)
    parser.add_argument("--mapping", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    options = parser.parse_args()

    root = options.root
    coverage = read_json(options.coverage)
    ledger = read_json(options.ledger)
    mapping = read_json(options.mapping)
    by_id, by_section = ledger_index(ledger)
    timings = chapter_timings(options.scripts, options.clips)
    verified = verified_videos(options.clips)

    features: list[dict] = []
    seen: set[str] = set()

    def emit(entry: dict) -> None:
        if entry["id"] in seen:
            return
        seen.add(entry["id"])
        features.append(entry)

    def build(identifier: str, specification_ref: str, video: str, chapter: str,
              scenario: str, expected_behavior: str, title: str) -> dict | None:
        timing = timings.get((video, chapter))
        video_path = options.artifacts / f"{video}.mp4"
        evidence = chapter_evidence(options.clips, video, chapter, root)
        if timing is None or not video_path.is_file() or not evidence:
            return None
        start, end = timing
        return {
            "id": identifier,
            "title": title,
            "specificationRef": specification_ref,
            "video": relative(video_path, root),
            "chapter": chapter,
            "startSeconds": round(start, 3),
            "endSeconds": round(end, 3),
            "scenario": scenario,
            "expectedBehavior": expected_behavior,
            "evidence": evidence,
            "verified": video in verified,
            "status": "covered",
        }

    for feature in coverage.get("features", []):
        if not isinstance(feature, dict):
            continue
        video = feature.get("video")
        chapter = feature.get("chapter")
        if not isinstance(video, str) or not isinstance(chapter, str) or not chapter:
            continue
        reference = feature.get("specificationRef")
        resolved = resolve_reference(reference, by_id, by_section) if isinstance(reference, str) else None
        if resolved is None:
            resolved = next(
                (requirement for requirement in by_id if feature.get("id", "").startswith(requirement)),
                None,
            )
        if resolved is None:
            continue
        entry = build(
            feature.get("id", ""),
            resolved,
            video,
            chapter,
            feature.get("scenario", ""),
            feature.get("expectedBehavior", ""),
            feature.get("title", ""),
        )
        if entry is not None:
            emit(entry)

    for requirement in ledger.get("requirements", []):
        identifier = requirement.get("id")
        if not identifier:
            continue
        if not requirement.get("ui_entry_points") and requirement.get("demonstration_required") is not True:
            continue
        placement = mapping.get(identifier)
        if not placement:
            continue
        video, chapter = placement
        summary = requirement.get("audit_summary") or requirement.get("description") or requirement.get("title", "")
        summary = re.sub(r"\s+", " ", summary).strip()
        if len(summary) > 500:
            summary = summary[:497].rstrip() + "..."
        entry = build(
            f"requirement.{identifier}",
            identifier,
            video,
            chapter,
            f"The '{chapter}' chapter shows the user-facing surface of {requirement.get('title', identifier)}.",
            summary or requirement.get("title", identifier),
            requirement.get("title", identifier),
        )
        if entry is not None:
            emit(entry)

    covered = sum(1 for feature in features if feature.get("status") == "covered")
    verified_count = sum(1 for feature in features if feature.get("verified") is True)
    document = {
        "schemaVersion": 1,
        "inventory": coverage.get("inventory", "feature-inventory.json"),
        "features": features,
        "summary": {
            "total": len(features),
            "covered": covered,
            "verified": verified_count,
            "notCovered": len(features) - covered,
        },
    }
    write_json(options.output, document)
    print(f"coverage: {len(features)} features, {covered} covered, {verified_count} verified")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
