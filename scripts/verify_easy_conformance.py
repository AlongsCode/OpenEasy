#!/usr/bin/env python3
"""Validate spec/editions.json and spec/easy_conformance/manifest.json integrity,
and optionally run C++ & Rust conformance suites.

Usage:
    python -X utf8 scripts/verify_easy_conformance.py
    python -X utf8 scripts/verify_easy_conformance.py --run-rust
    python -X utf8 scripts/verify_easy_conformance.py --run-cpp --easy-lang-build-dir build/easy_lang
    python -X utf8 scripts/verify_easy_conformance.py --run-all
"""

from __future__ import annotations

import argparse
import json
import os
import re
import subprocess
import sys
from collections import Counter
from pathlib import Path
from typing import Any

EXPECTED_STANDARD = "easy"
REQUIRED_LEGACY_STANDARD_ALIASES = {"e26"}
VALID_EDITION_STATUSES = {"stable", "reserved", "deprecated"}
VALID_FEATURE_SCOPES = {"shared", "desktop", "mobile"}
VALID_FEATURE_STATUSES = {"completed", "in_progress", "planned", "reserved"}
VALID_UNIFICATION_STATUSES = {"in_progress", "completed", "planned"}
VALID_EXCLUSION_UNIFICATION_STATUSES = {"unified_target", "platform_specific", "backend_split"}

VALID_CATEGORIES = {"lexer", "declarations", "modern", "ui_dsl"}
VALID_STAGES = {"lex", "decl", "parse", "stmt", "cond", "ui_dsl"}
VALID_CAPABILITIES = {"shared", "desktop", "mobile"}
VALID_EXPECT = {"pass", "fail"}
VALID_FILE_KINDS = {
    "Assembly",
    "Class",
    "WindowAssembly",
    "Globals",
    "DataTypes",
    "Constants",
    "ExternalLibrary",
    "UiDsl",
    "UiJson",
}
REQUIRED_CASE_FIELDS = ("id", "category", "stage", "capability", "expect", "file", "notes")


def repo_root() -> Path:
    return Path(__file__).resolve().parent.parent


def _is_safe_posix_relpath(rel_path: str) -> bool:
    return (
        bool(rel_path)
        and "\\" not in rel_path
        and not rel_path.startswith("/")
        and ".." not in Path(rel_path).parts
    )


def validate_editions(
    editions_path: Path,
    root: Path,
) -> tuple[list[str], dict[str, Any], dict[str, Any]]:
    errors: list[str] = []
    if not editions_path.is_file():
        return [f"Missing editions registry file: {editions_path}"], {}, {}

    try:
        raw = editions_path.read_text(encoding="utf-8")
        data = json.loads(raw)
    except Exception as exc:
        return [f"Failed to parse {editions_path} as UTF-8 JSON: {exc}"], {}, {}

    if not isinstance(data, dict):
        return ["spec/editions.json root must be a JSON object"], {}, {}

    if data.get("schema_version") != 1:
        errors.append(f"editions.json: expected schema_version == 1, got {data.get('schema_version')!r}")

    standard = data.get("standard")
    if standard != EXPECTED_STANDARD:
        errors.append(f"editions.json: expected standard == {EXPECTED_STANDARD!r}, got {standard!r}")

    if not isinstance(data.get("display_name"), str) or not data["display_name"].strip():
        errors.append("editions.json: display_name must be a non-empty string")

    default_edition = data.get("default_edition")
    if not isinstance(default_edition, str) or not default_edition.strip():
        errors.append("editions.json: default_edition must be a non-empty string")

    manifest_std = data.get("manifest_standard")
    legacy_aliases: list[str] = []
    if not isinstance(manifest_std, dict):
        errors.append("editions.json: manifest_standard must be an object")
    else:
        canonical = manifest_std.get("canonical")
        if canonical != EXPECTED_STANDARD:
            errors.append(
                f"editions.json: manifest_standard.canonical must be {EXPECTED_STANDARD!r}, got {canonical!r}"
            )
        raw_aliases = manifest_std.get("legacy_aliases")
        if not isinstance(raw_aliases, list) or not raw_aliases:
            errors.append("editions.json: manifest_standard.legacy_aliases must be a non-empty list")
        else:
            seen_legacy: set[str] = set()
            for idx, alias in enumerate(raw_aliases):
                if not isinstance(alias, str) or not alias.strip():
                    errors.append(f"editions.json: manifest_standard.legacy_aliases[{idx}] must be a non-empty string")
                    continue
                if alias == canonical:
                    errors.append(f"editions.json: legacy alias '{alias}' must not duplicate canonical standard")
                if alias in seen_legacy:
                    errors.append(f"editions.json: duplicate legacy standard alias '{alias}'")
                seen_legacy.add(alias)
                legacy_aliases.append(alias)
            missing_legacy = sorted(REQUIRED_LEGACY_STANDARD_ALIASES - seen_legacy)
            if missing_legacy:
                errors.append(
                    f"editions.json: manifest_standard.legacy_aliases missing required compatibility alias(es): {missing_legacy}"
                )
        if not isinstance(manifest_std.get("case_insensitive"), bool):
            errors.append("editions.json: manifest_standard.case_insensitive must be a boolean")
        if not isinstance(manifest_std.get("notes"), str) or not manifest_std["notes"].strip():
            errors.append("editions.json: manifest_standard.notes must be a non-empty string")

    principles = data.get("unification_principles")
    if not isinstance(principles, list) or not principles:
        errors.append("editions.json: unification_principles must be a non-empty list")
    else:
        for idx, item in enumerate(principles):
            if not isinstance(item, str) or not item.strip():
                errors.append(f"editions.json: unification_principles[{idx}] must be a non-empty string")

    conformance_suite = data.get("conformance_suite")
    if not isinstance(conformance_suite, str) or not _is_safe_posix_relpath(conformance_suite):
        errors.append(f"editions.json: conformance_suite must be a safe POSIX relative path, got {conformance_suite!r}")
    elif not (root / conformance_suite).is_file():
        errors.append(f"editions.json: conformance_suite does not exist: {root / conformance_suite}")

    editions_list = data.get("editions")
    registered: dict[str, dict[str, Any]] = {}
    features_by_key: dict[str, dict[str, Any]] = {}
    all_names: set[str] = set()
    if not isinstance(editions_list, list) or not editions_list:
        errors.append("editions.json: editions must be a non-empty list")
    else:
        for idx, ed in enumerate(editions_list):
            if not isinstance(ed, dict):
                errors.append(f"editions.json: editions[{idx}] must be an object")
                continue

            eid = ed.get("id")
            label = f"editions.json: editions[{idx}] ({eid})"
            if not isinstance(eid, str) or not eid.strip():
                errors.append(f"{label}: missing or empty string 'id'")
                continue
            eid_norm = eid.lower()
            if eid_norm in all_names:
                errors.append(f"{label}: duplicate edition id/alias '{eid}'")
            all_names.add(eid_norm)

            aliases = ed.get("aliases")
            if not isinstance(aliases, list):
                errors.append(f"{label}: 'aliases' must be a list of strings")
            else:
                for aidx, alias in enumerate(aliases):
                    if not isinstance(alias, str) or not alias.strip():
                        errors.append(f"{label}: aliases[{aidx}] must be a non-empty string")
                        continue
                    alias_norm = alias.lower()
                    if alias_norm in all_names:
                        errors.append(f"{label}: duplicate edition id/alias '{alias}'")
                    all_names.add(alias_norm)

            status = ed.get("status")
            if status not in VALID_EDITION_STATUSES:
                errors.append(f"{label}: invalid status {status!r} (expected one of {sorted(VALID_EDITION_STATUSES)})")

            year = ed.get("year")
            if isinstance(year, bool) or not isinstance(year, int) or year < 2026:
                errors.append(f"{label}: 'year' must be an integer >= 2026, got {year!r}")

            if not isinstance(ed.get("summary"), str) or not ed["summary"].strip():
                errors.append(f"{label}: missing or empty 'summary'")

            features = ed.get("features")
            if not isinstance(features, list) or not features:
                errors.append(f"{label}: 'features' must be a non-empty list")
            else:
                seen_features: set[str] = set()
                for fidx, feat in enumerate(features):
                    if not isinstance(feat, dict):
                        errors.append(f"{label}: features[{fidx}] must be an object")
                        continue
                    fid = feat.get("id")
                    flabel = f"{label}: features[{fidx}] ({fid})"
                    if not isinstance(fid, str) or not fid.strip():
                        errors.append(f"{label}: features[{fidx}].id must be a non-empty string")
                    elif fid in seen_features:
                        errors.append(f"{label}: duplicate feature id '{fid}'")
                    else:
                        seen_features.add(fid)
                    scope = feat.get("scope")
                    if scope not in VALID_FEATURE_SCOPES:
                        errors.append(f"{flabel}: scope invalid: {scope!r}")
                    if not isinstance(feat.get("summary"), str) or not feat["summary"].strip():
                        errors.append(f"{flabel}: summary must be a non-empty string")

                    raw_status = feat.get("status")
                    raw_unif_status = feat.get("unification_status")
                    if raw_status is not None and raw_status not in VALID_FEATURE_STATUSES:
                        errors.append(
                            f"{flabel}: invalid status {raw_status!r} "
                            f"(expected one of {sorted(VALID_FEATURE_STATUSES)})"
                        )
                    if raw_unif_status is not None and raw_unif_status not in VALID_FEATURE_STATUSES:
                        errors.append(
                            f"{flabel}: invalid unification_status {raw_unif_status!r} "
                            f"(expected one of {sorted(VALID_FEATURE_STATUSES)})"
                        )
                    if (
                        raw_status is not None
                        and raw_unif_status is not None
                        and raw_status != raw_unif_status
                    ):
                        errors.append(
                            f"{flabel}: conflicting status {raw_status!r} and "
                            f"unification_status {raw_unif_status!r}"
                        )

                    feat_targets: list[str] = []
                    raw_targets = feat.get("unification_targets")
                    if raw_targets is not None:
                        if not isinstance(raw_targets, list):
                            errors.append(f"{flabel}: unification_targets must be a list of target IDs")
                        else:
                            seen_ft: set[str] = set()
                            for tidx, tid in enumerate(raw_targets):
                                if not isinstance(tid, str) or not tid.strip():
                                    errors.append(
                                        f"{flabel}: unification_targets[{tidx}] must be a non-empty string"
                                    )
                                    continue
                                if tid in seen_ft:
                                    errors.append(
                                        f"{flabel}: duplicate unification target reference '{tid}'"
                                    )
                                    continue
                                seen_ft.add(tid)
                                feat_targets.append(tid)

                    if isinstance(fid, str) and fid.strip():
                        eff_status = raw_status if raw_status is not None else raw_unif_status
                        features_by_key[f"{eid}:{fid}"] = {
                            "edition": eid,
                            "id": fid,
                            "scope": scope,
                            "status": eff_status,
                            "unification_targets": feat_targets,
                        }

            registered[eid] = {
                "status": status,
                "aliases": aliases if isinstance(aliases, list) else [],
                "feature_count": len(features) if isinstance(features, list) else 0,
            }

    if "e26" not in registered:
        errors.append("editions.json: must register baseline edition 'e26'")
    elif registered["e26"]["status"] != "stable":
        errors.append(f"editions.json: baseline edition 'e26' must have status 'stable', got {registered['e26']['status']!r}")

    if "e27" not in registered:
        errors.append("editions.json: must register reserved evolution edition 'e27'")
    elif registered["e27"]["status"] != "reserved":
        errors.append(f"editions.json: edition 'e27' must have status 'reserved', got {registered['e27']['status']!r}")

    if isinstance(default_edition, str) and default_edition:
        if default_edition not in registered:
            errors.append(f"editions.json: default_edition '{default_edition}' is not registered in editions[]")
        elif registered[default_edition]["status"] != "stable":
            errors.append(
                f"editions.json: default_edition '{default_edition}' must have status 'stable'"
            )

    summary = {
        "standard": standard,
        "default_edition": default_edition,
        "legacy_standard_aliases": legacy_aliases,
        "conformance_suite": conformance_suite,
        "editions": registered,
    }
    details = {
        "default_edition": default_edition,
        "conformance_suite": conformance_suite,
        "editions": registered,
        "features": features_by_key,
    }
    return errors, summary, details


def validate_manifest(
    conformance_dir: Path,
    editions_meta: dict[str, Any],
) -> tuple[list[str], dict[str, Any], dict[str, Any]]:
    errors: list[str] = []
    manifest_path = conformance_dir / "manifest.json"
    if not manifest_path.is_file():
        return [f"Missing manifest file: {manifest_path}"], {}, {}

    try:
        raw = manifest_path.read_text(encoding="utf-8")
        data = json.loads(raw)
    except Exception as exc:
        return [f"Failed to parse {manifest_path} as UTF-8 JSON: {exc}"], {}, {}

    if not isinstance(data, dict):
        return ["manifest.json root must be a JSON object"], {}, {}

    if data.get("schema_version") != 1:
        errors.append(f"manifest.json: expected schema_version == 1, got {data.get('schema_version')!r}")

    standard = data.get("standard")
    if standard != EXPECTED_STANDARD:
        errors.append(f"manifest.json: expected standard == {EXPECTED_STANDARD!r}, got {standard!r}")
    elif editions_meta.get("standard") and standard != editions_meta["standard"]:
        errors.append(
            f"manifest.json: standard {standard!r} does not match editions.json standard {editions_meta['standard']!r}"
        )

    edition = data.get("edition")
    registered_editions = editions_meta.get("editions", {})
    if not isinstance(edition, str) or not edition.strip():
        errors.append("manifest.json: missing or empty required string field 'edition'")
    elif registered_editions and edition not in registered_editions:
        errors.append(
            f"manifest.json: edition {edition!r} is not registered in spec/editions.json "
            f"(registered: {sorted(registered_editions.keys())})"
        )

    if not isinstance(data.get("description"), str) or not data["description"].strip():
        errors.append("manifest.json: description must be a non-empty string")

    caps = data.get("capabilities")
    if not isinstance(caps, dict) or not VALID_CAPABILITIES.issubset(caps.keys()):
        errors.append("manifest.capabilities must define 'shared', 'desktop', and 'mobile'")
    else:
        for cap_key in sorted(VALID_CAPABILITIES):
            if not isinstance(caps.get(cap_key), str) or not caps[cap_key].strip():
                errors.append(f"manifest.capabilities.{cap_key} must be a non-empty string")

    exclusions = data.get("intentional_exclusions")
    exclusion_records: list[dict[str, Any]] = []
    if not isinstance(exclusions, list) or len(exclusions) == 0:
        errors.append("manifest.intentional_exclusions must be a non-empty list")
    else:
        for idx, ex in enumerate(exclusions):
            if not isinstance(ex, dict):
                errors.append(f"intentional_exclusions[{idx}] must be an object")
                continue
            for field in ("feature", "supported_by", "excluded_in", "reason"):
                if not isinstance(ex.get(field), str) or not ex[field].strip():
                    errors.append(f"intentional_exclusions[{idx}].{field} must be a non-empty string")
            u_status = ex.get("unification_status")
            if u_status is not None and u_status not in VALID_EXCLUSION_UNIFICATION_STATUSES:
                errors.append(
                    f"intentional_exclusions[{idx}].unification_status invalid: {u_status!r}"
                )
            exclusion_records.append({
                "feature": ex.get("feature"),
                "unification_status": u_status,
            })

    cases = data.get("cases")
    if not isinstance(cases, list) or len(cases) == 0:
        errors.append("manifest.cases must be a non-empty list")
        return errors, {}, {}

    seen_ids: set[str] = set()
    cases_by_id: dict[str, dict[str, str]] = {}
    referenced_files: set[str] = set()
    by_category: Counter[str] = Counter()
    by_capability: Counter[str] = Counter()
    by_expect: Counter[str] = Counter()
    cat_expect: dict[str, set[str]] = {c: set() for c in VALID_CATEGORIES}

    for idx, case in enumerate(cases):
        if not isinstance(case, dict):
            errors.append(f"cases[{idx}] must be an object")
            continue

        cid = case.get("id")
        label = f"cases[{idx}] ({cid})"
        for field in REQUIRED_CASE_FIELDS:
            val = case.get(field)
            if not isinstance(val, str) or not val.strip():
                errors.append(f"{label}: missing or empty required string field '{field}'")

        category = case.get("category", "")
        stage = case.get("stage", "")
        capability = case.get("capability", "")
        expect = case.get("expect", "")
        rel_file = case.get("file", "")

        if isinstance(cid, str) and cid:
            if cid in seen_ids:
                errors.append(f"{label}: duplicate case id '{cid}'")
            seen_ids.add(cid)
            cases_by_id[cid] = {
                "category": category if isinstance(category, str) else "",
                "stage": stage if isinstance(stage, str) else "",
                "capability": capability if isinstance(capability, str) else "",
                "expect": expect if isinstance(expect, str) else "",
            }

        if category not in VALID_CATEGORIES:
            errors.append(f"{label}: invalid category '{category}'")
        if stage not in VALID_STAGES:
            errors.append(f"{label}: invalid stage '{stage}'")
        if capability not in VALID_CAPABILITIES:
            errors.append(f"{label}: invalid capability '{capability}'")
        if expect not in VALID_EXPECT:
            errors.append(f"{label}: invalid expect '{expect}'")

        file_kind = case.get("file_kind")
        if file_kind is not None and file_kind not in VALID_FILE_KINDS:
            errors.append(f"{label}: invalid file_kind '{file_kind}'")

        # Both desktop (easy_lang) and mobile (openeasy-mobilec) validate
        # lex/parse/cond/ui_dsl/decl/stmt stages; keep only valid stage checks.

        if isinstance(rel_file, str) and rel_file:
            if not _is_safe_posix_relpath(rel_file):
                errors.append(f"{label}: file path must be a safe POSIX relative path: '{rel_file}'")
            elif not rel_file.startswith("cases/"):
                errors.append(f"{label}: fixture path must live under 'cases/': '{rel_file}'")
            else:
                abs_file = conformance_dir / rel_file
                if not abs_file.is_file():
                    errors.append(f"{label}: fixture file does not exist: {abs_file}")
                else:
                    try:
                        abs_file.read_bytes().decode("utf-8")
                    except UnicodeDecodeError as exc:
                        errors.append(f"{label}: fixture is not valid UTF-8 ({rel_file}): {exc}")
                if rel_file in referenced_files:
                    errors.append(f"{label}: duplicate fixture file reference '{rel_file}'")
                referenced_files.add(rel_file)

        if category in VALID_CATEGORIES and expect in VALID_EXPECT:
            by_category[category] += 1
            by_capability[capability] += 1
            by_expect[expect] += 1
            cat_expect[category].add(expect)

    # Validate unification_targets cross-references against cases[]
    unification_targets = data.get("unification_targets")
    targets_by_id: dict[str, dict[str, Any]] = {}
    if not isinstance(unification_targets, list) or len(unification_targets) == 0:
        errors.append("manifest.unification_targets must be a non-empty list")
    else:
        seen_target_ids: set[str] = set()
        for idx, target in enumerate(unification_targets):
            if not isinstance(target, dict):
                errors.append(f"unification_targets[{idx}] must be an object")
                continue
            tid = target.get("id")
            tlabel = f"unification_targets[{idx}] ({tid})"
            if not isinstance(tid, str) or not tid.strip():
                errors.append(f"{tlabel}: missing or empty string 'id'")
            elif tid in seen_target_ids:
                errors.append(f"{tlabel}: duplicate unification target id '{tid}'")
            else:
                seen_target_ids.add(tid)
            tcat = target.get("category")
            if tcat not in VALID_CATEGORIES:
                errors.append(f"{tlabel}: invalid category {tcat!r}")
            tstatus = target.get("status")
            if tstatus not in VALID_UNIFICATION_STATUSES:
                errors.append(f"{tlabel}: invalid status {tstatus!r}")
            if not isinstance(target.get("description"), str) or not target["description"].strip():
                errors.append(f"{tlabel}: description must be a non-empty string")

            parsed_lists: dict[str, list[str]] = {}
            for list_field in ("promote_from_desktop", "keep_desktop", "shared_cases"):
                case_refs = target.get(list_field, [])
                if not isinstance(case_refs, list):
                    errors.append(f"{tlabel}: {list_field} must be a list of case IDs")
                    parsed_lists[list_field] = []
                    continue
                seen_refs: set[str] = set()
                valid_refs: list[str] = []
                for ref in case_refs:
                    if not isinstance(ref, str) or ref not in seen_ids:
                        errors.append(f"{tlabel}: {list_field} references unknown case id {ref!r}")
                        continue
                    if ref in seen_refs:
                        errors.append(f"{tlabel}: {list_field} has duplicate case id '{ref}'")
                        continue
                    seen_refs.add(ref)
                    valid_refs.append(ref)
                parsed_lists[list_field] = valid_refs

            promote_refs = parsed_lists["promote_from_desktop"]
            keep_refs = parsed_lists["keep_desktop"]
            shared_refs = parsed_lists["shared_cases"]

            overlap = sorted(set(promote_refs) & set(keep_refs))
            if overlap:
                errors.append(
                    f"{tlabel}: promote_from_desktop and keep_desktop overlap on case(s): {overlap}"
                )

            for ref in keep_refs:
                cap = cases_by_id[ref]["capability"]
                if cap != "desktop":
                    errors.append(
                        f"{tlabel}: keep_desktop case '{ref}' must have capability='desktop', got '{cap}'"
                    )

            for ref in shared_refs:
                cap = cases_by_id[ref]["capability"]
                if cap != "shared":
                    errors.append(
                        f"{tlabel}: shared_cases entry '{ref}' must have capability='shared', got '{cap}'"
                    )

            planned = target.get("planned_shared_cases", [])
            planned_clean: list[str] = []
            if not isinstance(planned, list) or any(not isinstance(x, str) or not x.strip() for x in planned):
                errors.append(f"{tlabel}: planned_shared_cases must be a list of non-empty strings")
            else:
                seen_planned: set[str] = set()
                for item in planned:
                    if item in seen_planned:
                        errors.append(f"{tlabel}: duplicate planned_shared_cases entry '{item}'")
                        continue
                    seen_planned.add(item)
                    planned_clean.append(item)
                    if item in cases_by_id and cases_by_id[item]["capability"] == "shared":
                        errors.append(
                            f"{tlabel}: planned_shared_cases entry '{item}' already exists with "
                            "capability='shared'; move it to shared_cases"
                        )

            edition_features = target.get("edition_features")
            parsed_ed_features: list[str] = []
            if not isinstance(edition_features, list) or len(edition_features) == 0:
                errors.append(
                    f"{tlabel}: edition_features must be a non-empty list of '<edition>:<feature_id>' references"
                )
            else:
                seen_ef: set[str] = set()
                for ef_idx, ef in enumerate(edition_features):
                    if not isinstance(ef, str) or ":" not in ef:
                        errors.append(
                            f"{tlabel}: edition_features[{ef_idx}] must be '<edition>:<feature_id>', got {ef!r}"
                        )
                        continue
                    ed_part, feat_part = ef.split(":", 1)
                    if not ed_part.strip() or not feat_part.strip():
                        errors.append(
                            f"{tlabel}: edition_features[{ef_idx}] has empty edition or feature id: {ef!r}"
                        )
                        continue
                    if ef in seen_ef:
                        errors.append(f"{tlabel}: duplicate edition_features entry '{ef}'")
                        continue
                    seen_ef.add(ef)
                    parsed_ed_features.append(ef)

            if tstatus == "completed":
                if not shared_refs:
                    errors.append(f"{tlabel}: completed target must list at least one shared_cases entry")
                if planned_clean:
                    errors.append(
                        f"{tlabel}: completed target still lists unfinished planned_shared_cases: {planned_clean}"
                    )
                shared_set = set(shared_refs)
                for ref in promote_refs:
                    cap = cases_by_id[ref]["capability"]
                    if cap != "shared":
                        errors.append(
                            f"{tlabel}: completed target still has promote_from_desktop case '{ref}' "
                            f"with capability='{cap}' (expected 'shared')"
                        )
                    if ref not in shared_set:
                        errors.append(
                            f"{tlabel}: completed target promotes '{ref}' but omits it from shared_cases"
                        )

            if isinstance(tid, str) and tid.strip():
                targets_by_id[tid] = {
                    "id": tid,
                    "category": tcat,
                    "status": tstatus,
                    "edition_features": parsed_ed_features,
                    "promote_from_desktop": promote_refs,
                    "keep_desktop": keep_refs,
                    "shared_cases": shared_refs,
                    "planned_shared_cases": planned_clean,
                }

        # Prevent stale `unified_target` exclusions once every unification target is completed.
        if targets_by_id and all(t["status"] == "completed" for t in targets_by_id.values()):
            for ex_rec in exclusion_records:
                if ex_rec["unification_status"] == "unified_target":
                    errors.append(
                        f"intentional_exclusions entry '{ex_rec['feature']}' still has "
                        "unification_status='unified_target' although all unification_targets are completed"
                    )

    # Check coverage invariants: every category must have both pass and fail fixtures.
    for cat, expects in sorted(cat_expect.items()):
        if expects != VALID_EXPECT:
            errors.append(f"Category '{cat}' must cover both pass and fail cases (found: {sorted(expects)})")

    for cap in sorted(VALID_CAPABILITIES):
        if by_capability[cap] == 0:
            errors.append(f"Capability '{cap}' has zero conformance fixtures")

    # Zero orphan fixtures on disk under spec/easy_conformance/cases/
    cases_dir = conformance_dir / "cases"
    if not cases_dir.is_dir():
        errors.append(f"Missing fixture directory: {cases_dir}")
    else:
        disk_files = {
            p.relative_to(conformance_dir).as_posix()
            for p in cases_dir.rglob("*")
            if p.is_file()
        }
        orphans = sorted(disk_files - referenced_files)
        for orphan in orphans:
            errors.append(f"Orphan fixture file not listed in manifest.json: {orphan}")

    summary = {
        "standard": standard,
        "edition": edition,
        "total_cases": len(cases),
        "by_category": dict(sorted(by_category.items())),
        "by_capability": dict(sorted(by_capability.items())),
        "by_expect": dict(sorted(by_expect.items())),
        "desktop_runnable": by_capability["shared"] + by_capability["desktop"],
        "mobile_runnable": by_capability["shared"] + by_capability["mobile"],
        "unification_targets": len(unification_targets) if isinstance(unification_targets, list) else 0,
        "intentional_exclusions": len(exclusions) if isinstance(exclusions, list) else 0,
    }
    details = {
        "cases": cases_by_id,
        "unification_targets": targets_by_id,
        "exclusions": exclusion_records,
    }
    return errors, summary, details


def extract_rust_promotable_case_ids(rust_tests_dir: Path) -> list[str]:
    """Scan mobile_rt/compiler/tests (single-file or split module layout) for
    `conformance_promotable_desktop_cases_pass_on_mobile_frontend` promotable_ids."""
    if not rust_tests_dir.is_dir():
        return []
    pattern = re.compile(
        r"fn\s+conformance_promotable_desktop_cases_pass_on_mobile_frontend\b"
        r".*?let\s+promotable_ids\s*=\s*\[(.*?)\];",
        flags=re.DOTALL,
    )
    for rs_path in sorted(rust_tests_dir.rglob("*.rs")):
        if not rs_path.is_file():
            continue
        try:
            text = rs_path.read_text(encoding="utf-8")
        except OSError:
            continue
        fn_match = pattern.search(text)
        if fn_match:
            return re.findall(r'"([^"]+)"', fn_match.group(1))
    return []


def validate_cross_consistency(
    editions_details: dict[str, Any],
    manifest_details: dict[str, Any],
    conformance_dir: Path,
    root: Path,
) -> tuple[list[str], dict[str, int]]:
    errors: list[str] = []

    suite_rel = editions_details.get("conformance_suite")
    if isinstance(suite_rel, str) and _is_safe_posix_relpath(suite_rel):
        expected_manifest = (conformance_dir / "manifest.json").resolve()
        declared_manifest = (root / suite_rel).resolve()
        if declared_manifest != expected_manifest:
            errors.append(
                f"editions.json conformance_suite '{suite_rel}' does not point to spec/easy_conformance/manifest.json"
            )

    features: dict[str, dict[str, Any]] = editions_details.get("features", {})
    targets: dict[str, dict[str, Any]] = manifest_details.get("unification_targets", {})
    cases: dict[str, dict[str, str]] = manifest_details.get("cases", {})
    default_edition = editions_details.get("default_edition")

    # 1. Every non-baseline shared evolution feature (unless reserved) must declare unification_targets.
    for fkey, feat in sorted(features.items()):
        eid = feat.get("edition")
        scope = feat.get("scope")
        fstatus = feat.get("status")
        ftargets = feat.get("unification_targets", [])
        if eid != default_edition and scope == "shared" and fstatus != "reserved":
            if not ftargets:
                errors.append(
                    f"cross-check: editions.json feature '{fkey}' (scope='shared', status={fstatus!r}) "
                    "must declare non-empty unification_targets linking to manifest.json"
                )

    # 2. Verify editions.json -> manifest.json target links, symmetry, and status agreement.
    link_count = 0
    for fkey, feat in sorted(features.items()):
        ftargets = feat.get("unification_targets", [])
        if not ftargets:
            continue
        fstatus = feat.get("status")
        if fstatus is None:
            errors.append(
                f"cross-check: editions.json feature '{fkey}' links to unification_targets {ftargets} "
                "but omits status/unification_status"
            )
            continue

        linked_statuses: list[str] = []
        for tid in ftargets:
            link_count += 1
            if tid not in targets:
                errors.append(
                    f"cross-check: editions.json feature '{fkey}' references unknown "
                    f"manifest.json unification_target '{tid}'"
                )
                continue
            target = targets[tid]
            if fkey not in target.get("edition_features", []):
                errors.append(
                    f"cross-check: editions.json feature '{fkey}' references target '{tid}', "
                    f"but manifest.json unification_targets[{tid!r}].edition_features omits '{fkey}'"
                )
            tstatus = target.get("status")
            if isinstance(tstatus, str):
                linked_statuses.append(tstatus)

        if not linked_statuses:
            continue

        if all(st == "completed" for st in linked_statuses):
            if fstatus != "completed":
                errors.append(
                    f"cross-check: editions.json feature '{fkey}' has status={fstatus!r}, "
                    f"but all linked manifest.json unification_targets {ftargets} are 'completed'"
                )
        elif all(st == "planned" for st in linked_statuses):
            if fstatus != "planned":
                errors.append(
                    f"cross-check: editions.json feature '{fkey}' has status={fstatus!r}, "
                    f"but linked manifest.json unification_targets {ftargets} are all 'planned'"
                )
        else:
            if fstatus not in {"in_progress", "planned"}:
                errors.append(
                    f"cross-check: editions.json feature '{fkey}' has status={fstatus!r}, "
                    f"which conflicts with linked manifest.json target statuses "
                    f"{dict(zip(ftargets, linked_statuses))}"
                )

    # 3. Verify manifest.json -> editions.json reverse links and symmetry.
    for tid, target in sorted(targets.items()):
        for fkey in target.get("edition_features", []):
            if fkey not in features:
                errors.append(
                    f"cross-check: manifest.json unification_target '{tid}' references unknown "
                    f"editions.json feature '{fkey}'"
                )
                continue
            feat = features[fkey]
            if tid not in feat.get("unification_targets", []):
                errors.append(
                    f"cross-check: manifest.json unification_target '{tid}' references '{fkey}', "
                    f"but editions.json feature '{fkey}' omits '{tid}' from unification_targets"
                )

    # 4. Verify every case verified by Rust's conformance_promotable_desktop_cases_pass_on_mobile_frontend
    #    is marked capability='shared' in manifest.json.
    rust_tests_dir = root / "mobile_rt" / "compiler" / "tests"
    promotable_ids = extract_rust_promotable_case_ids(rust_tests_dir)
    for cid in promotable_ids:
        if cid not in cases:
            errors.append(
                f"cross-check: conformance_tests promotable_ids references unknown case '{cid}'"
            )
            continue
        cap = cases[cid]["capability"]
        if cap != "shared":
            errors.append(
                f"cross-check: case '{cid}' passes conformance_promotable_desktop_cases_pass_on_mobile_frontend "
                f"but still has capability='{cap}' in manifest.json (expected 'shared')"
            )

    stats = {
        "feature_target_links": link_count,
        "rust_promotable_checked": len(promotable_ids),
    }
    return errors, stats


def run_rust_runner(root: Path) -> int:
    env = os.environ.copy()
    env["OPENEASY_REPO_ROOT"] = str(root)
    env["RUSTFLAGS"] = "-D warnings"
    cmd = ["cargo", "test", "--locked", "--test", "conformance_tests"]
    print(f"[verify_easy_conformance] Running Rust suite: {' '.join(cmd)}")
    proc = subprocess.run(cmd, cwd=root / "mobile_rt" / "compiler", env=env)
    return proc.returncode


def run_cpp_runner(root: Path, build_dir: Path | None) -> int:
    candidate_dirs = []
    if build_dir is not None:
        candidate_dirs.append(build_dir if build_dir.is_absolute() else (root / build_dir))
    candidate_dirs.extend([
        root / "build" / "easy_lang",
        root / "easy_lang" / "build-x64",
        root / "easy_lang" / "build",
    ])
    exe_names = ["easy_lang_tests.exe", "easy_lang_tests"]
    for d in candidate_dirs:
        for name in exe_names:
            cand = d / name
            if cand.is_file():
                env = os.environ.copy()
                env["OPENEASY_REPO_ROOT"] = str(root)
                print(f"[verify_easy_conformance] Running C++ suite: {cand}")
                proc = subprocess.run([str(cand)], cwd=root, env=env)
                return proc.returncode
    print(
        "[verify_easy_conformance] ERROR: easy_lang_tests executable not found. "
        "Build easy_lang with -DEASY_LANG_BUILD_TESTS=ON or pass --easy-lang-build-dir.",
        file=sys.stderr,
    )
    return 2


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Validate spec/editions.json and Easy language conformance manifest/fixtures, "
        "and optionally invoke C++/Rust runners."
    )
    parser.add_argument("--run-cpp", action="store_true", help="Invoke easy_lang_tests C++ runner.")
    parser.add_argument("--run-rust", action="store_true", help="Invoke mobile_rt/compiler Rust runner.")
    parser.add_argument("--run-all", action="store_true", help="Invoke both C++ and Rust runners.")
    parser.add_argument(
        "--easy-lang-build-dir",
        type=Path,
        default=None,
        help="Optional build directory containing easy_lang_tests executable.",
    )
    parser.add_argument("--json", action="store_true", help="Print validation summary as JSON.")
    args = parser.parse_args(argv)

    root = repo_root()
    editions_path = root / "spec" / "editions.json"
    conformance_dir = root / "spec" / "easy_conformance"

    editions_errors, editions_summary, editions_details = validate_editions(editions_path, root)
    manifest_errors, manifest_summary, manifest_details = validate_manifest(conformance_dir, editions_summary)
    cross_errors, cross_stats = validate_cross_consistency(
        editions_details, manifest_details, conformance_dir, root
    )

    errors = [*editions_errors, *manifest_errors, *cross_errors]

    if errors:
        print(f"[verify_easy_conformance] FAIL ({len(errors)} error(s)):", file=sys.stderr)
        for err in errors:
            print(f"  - {err}", file=sys.stderr)
        return 1

    if args.json:
        print(
            json.dumps(
                {
                    "status": "ok",
                    "editions": editions_summary,
                    "summary": manifest_summary,
                    "cross_checks": cross_stats,
                },
                ensure_ascii=False,
                indent=2,
            )
        )
    else:
        registered_editions = ", ".join(
            f"{eid}({info['status']})"
            for eid, info in editions_summary["editions"].items()
        )
        print(
            "[verify_easy_conformance] PASS: "
            f"standard={manifest_summary['standard']} edition={manifest_summary['edition']} "
            f"[editions: {registered_editions}; legacy_aliases={editions_summary['legacy_standard_aliases']}]"
        )
        print(
            "  fixtures: "
            f"{manifest_summary['total_cases']} verified "
            f"(shared={manifest_summary['by_capability'].get('shared', 0)}, "
            f"desktop={manifest_summary['by_capability'].get('desktop', 0)}, "
            f"mobile={manifest_summary['by_capability'].get('mobile', 0)}; "
            f"pass={manifest_summary['by_expect'].get('pass', 0)}, "
            f"fail={manifest_summary['by_expect'].get('fail', 0)}; "
            f"unification_targets={manifest_summary['unification_targets']}; "
            f"exclusions={manifest_summary['intentional_exclusions']}; "
            f"cross_links={cross_stats['feature_target_links']}; "
            f"promotable_checked={cross_stats['rust_promotable_checked']}; "
            "0 orphan fixtures)"
        )
        print(
            "  categories: "
            + ", ".join(f"{k}={v}" for k, v in manifest_summary["by_category"].items())
        )

    run_cpp = args.run_cpp or args.run_all
    run_rust = args.run_rust or args.run_all

    if run_cpp:
        rc = run_cpp_runner(root, args.easy_lang_build_dir)
        if rc != 0:
            return rc
    if run_rust:
        rc = run_rust_runner(root)
        if rc != 0:
            return rc

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
