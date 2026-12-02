#!/usr/bin/env python3
"""Validate the HFS/APFS corpus provenance ledger without downloading payloads."""
from pathlib import Path
import hashlib
import json
import re

ROOT = Path(__file__).resolve().parents[1]
LEDGER = ROOT / "tests/fixtures/hfs-apfs-corpus.json"
data = json.loads(LEDGER.read_text(encoding="utf-8"))
assert data["schema_version"] == 1
assert (ROOT / data["policy"]).is_file()
approved = {}
for artifact in data["approved_redistributable_artifacts"]:
    path = ROOT / artifact["path"]
    assert path.is_file(), artifact["path"]
    assert re.fullmatch(r"[0-9a-f]{64}", artifact["sha256"])
    assert hashlib.sha256(path.read_bytes()).hexdigest() == artifact["sha256"], artifact["path"]
    assert artifact["source_url"].startswith("https://")
    assert artifact["source_revision"] and artifact["license_basis"]
    assert (ROOT / artifact["notice"]).is_file(), artifact["path"]
    assert artifact["content_review"]
    approved[artifact["path"]] = artifact
for candidate in data.get("pending_external_candidates", []):
    assert candidate["release_url"].startswith("https://")
    assert candidate["asset_url"].startswith("https://")
    assert candidate["upstream_status"] == "pre-release"
    assert re.fullmatch(r"[0-9a-f]{40}", candidate["immutable_revision"])
    assert re.fullmatch(r"[0-9a-f]{64}", candidate["asset_sha256_published_and_verified"])
    assert "pending" in candidate["status"] and "not copied" in candidate["status"]
    assert "not redistribute" in candidate["license_review"] or "do not redistribute" in candidate["license_review"]
ids = [suite["id"] for suite in data["suites"]]
assert len(ids) == len(set(ids)), "duplicate suite id"
for suite in data["suites"]:
    assert (ROOT / suite["path"]).is_file(), suite["id"]
    assert suite["origin"] in {
        "authored_synthetic",
        "external_pinned_source_license_review_pending",
        "external_apple_payload_not_redistributable",
        "external_redistributable_verified",
    }, suite["id"]
    assert suite["coverage"] and suite["limitations"], suite["id"]
    if suite["origin"] == "authored_synthetic":
        assert (ROOT / suite["fixture_generator"]).is_file(), suite["id"]
    if suite["origin"] == "external_pinned_source_license_review_pending":
        assert len(suite["immutable_revision"]) >= 12, suite["id"]
        assert "license" in " ".join(suite["limitations"]).lower(), suite["id"]
    if suite["origin"] == "external_redistributable_verified":
        assert suite["artifact"] in approved, suite["id"]
for gap in data["uncovered_or_not_yet_approved"]:
    assert isinstance(gap, str) and gap.strip()
print(f"PASS corpus ledger: {len(data['suites'])} suites; "
      f"{len(data['uncovered_or_not_yet_approved'])} explicit gaps; "
      f"{len(approved)} approved artifacts with pinned hash/notice; "
      f"{len(data.get('pending_external_candidates', []))} external candidates still held; ledger check downloaded nothing")
