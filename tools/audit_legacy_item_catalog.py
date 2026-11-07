#!/usr/bin/env python3
"""Read-only audit of legacy ItemPool XML, never an automatic DB import.

Usage: python tools/audit_legacy_item_catalog.py --root <gameworld-config> --output <audit.json>
The root contains itemmanager.xml and item/<category>/<id>.xml.
No gameplay definitions are activated by this tool.
"""
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import re
import sys
import xml.etree.ElementTree as ET

CATEGORIES = {"equipment", "expense", "gift", "other", "virtual"}
FIELDS = ("search_type", "color", "isbind", "candiscard", "cansell", "sellprice",
          "recycltype", "recyclget", "pile_limit", "time_length", "invalid_time",
          "limit_prof", "limit_sex", "limit_level", "use_type", "use_daytimes",
          "colddown_id", "server_colddown", "param1", "param2", "param3",
          "param4", "param5", "need_gold", "item_num", "sub_type")
PATH_PATTERN = re.compile(r"^item/(equipment|expense|gift|other|virtual)/([0-9]+)\.xml$")


def xml_root(path: Path):
    data = path.read_bytes()
    # Keep the parser deliberately narrow; source XML comes from the legacy game.
    if b"<!DOCTYPE" in data.upper() or b"<!ENTITY" in data.upper():
        raise ValueError("DTD/entities are not permitted")
    return ET.fromstring(data), hashlib.sha256(data).hexdigest()


def numeric(text: str, field: str) -> int:
    if not re.fullmatch(r"-?[0-9]+", text.strip()):
        raise ValueError(f"invalid integer for {field}")
    value = int(text.strip())
    if value < -(2**63) or value > 2**63 - 1:
        raise ValueError(f"out of range integer for {field}")
    return value


def item_record(root: Path, path: str, group: str):
    match = PATH_PATTERN.fullmatch(path)
    if not match:
        raise ValueError("unexpected path/category")
    full_path = (root / path).resolve()
    if not full_path.is_relative_to(root.resolve()):
        raise ValueError("source path leaves catalog directory")
    if not full_path.is_file():
        raise FileNotFoundError(path)
    doc, digest = xml_root(full_path)
    if doc.tag != "config":
        raise ValueError("item XML root must be config")
    values = {}
    for child in doc:
        if child.tag in values:
            raise ValueError("duplicate XML node: " + child.tag)
        values[child.tag] = (child.text or "").strip()
    item_id = numeric(values.get("id", ""), "id")
    if item_id <= 0 or item_id != int(match.group(2)):
        raise ValueError("item ID mismatches XML filename")
    stack = numeric(values.get("pile_limit", "1"), "pile_limit")
    if stack <= 0 or stack > 2**32 - 1:
        raise ValueError("invalid pile_limit")
    selected = {}
    for field in FIELDS:
        if field in values and values[field] != "":
            selected[field] = numeric(values[field], field)
    for flag in ("isbind", "candiscard", "cansell"):
        if flag in selected and selected[flag] not in (0, 1):
            raise ValueError("invalid boolean " + flag)
    return {"legacy_id": item_id, "source_group": group, "source_path": path,
            "source_kind": match.group(1), "legacy_name": values.get("name", ""),
            "sha256": digest, "legacy_stack_limit": stack,
            "legacy_parameters": selected, "approval": "PENDING_DESIGN_REVIEW"}


def audit(root: Path):
    source, _ = xml_root(root / "itemmanager.xml")
    if source.tag != "config":
        raise ValueError("index XML root must be config")
    entries, issues = [], []
    seen_path, seen_id = set(), set()
    groups = Counter()
    for group in source:
        if not isinstance(group.tag, str):
            continue
        for node in group:
            if node.tag != "path":
                issues.append({"group": group.tag, "error": "non-path child"})
                continue
            path = (node.text or "").strip().replace("\\", "/")
            groups[group.tag] += 1
            if path in seen_path:
                issues.append({"group": group.tag, "path": path, "error": "duplicate path"})
                continue
            seen_path.add(path)
            try:
                record = item_record(root, path, group.tag)
                if record["legacy_id"] in seen_id:
                    raise ValueError("duplicate legacy item ID")
                seen_id.add(record["legacy_id"])
                entries.append(record)
            except (ValueError, OSError, ET.ParseError) as exc:
                issues.append({"group": group.tag, "path": path,
                               "error": type(exc).__name__ + ": " + str(exc)})
    entries.sort(key=lambda row: row["legacy_id"])
    return {"format": "mistland-legacy-item-audit-v1",
            "safe_to_import_into_game": False,
            "source": str((root / "itemmanager.xml").resolve()),
            "indexed_count": sum(groups.values()),
            "readable_count": len(entries), "issue_count": len(issues),
            "groups": dict(sorted(groups.items())), "items": entries, "issues": issues}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", required=True, type=Path,
                        help="Directory containing itemmanager.xml and item/")
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()
    try:
        report = audit(args.root.resolve())
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n",
                               encoding="utf-8")
        print(f"Items indexed={report['indexed_count']} readable={report['readable_count']} "
              f"issues={report['issue_count']}; no items activated")
        return 0 if report["issue_count"] == 0 else 2
    except (OSError, ValueError, ET.ParseError) as exc:
        print(f"Item audit failed: {exc}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
