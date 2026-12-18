#!/usr/bin/env python3
"""Publish Sample Dicer release artifacts to Gumroad cleanly and idempotently.

Targets the free Sample Dicer product only, preserves the "Sample Dicer Manual"
folder intact, uploads the 6 macOS/Windows release binaries, and organizes them
into a single "Sample Dicer <version>" folder in Gumroad rich content.
"""

from __future__ import annotations

import argparse
import copy
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import urllib.parse
import uuid

DEFAULT_PRODUCT_ID = "K3s4kpbZh0NFfB_giC2uLg=="
DEFAULT_PAGE_ID = "RmZ7ujhIiJC3J6-0qC4FAQ=="
DEFAULT_MANUAL_FOLDER = "Sample Dicer Manual"
DEFAULT_MANUAL_FOLDER_UID = "0007bae3-23c3-4b4e-bdee-702eb0b905f3"
DEFAULT_RELEASE_FOLDER_UID = "ba8b8468-ad9e-6699-07c2-24dc318168a8"
VERSION_RE = re.compile(r"^\d+\.\d+\.\d+([.-][A-Za-z0-9.]+)?$")


def expected_assets(version: str) -> list[tuple[str, str]]:
    """Return ordered (filename, display_name) pairs for a release."""
    return [
        (f"Sample-Dicer-{version}-macOS-Universal.pkg", f"Sample-Dicer-{version}-macOS-Universal"),
        (f"Sample-Dicer-{version}-macOS-Universal-AU.zip", f"Sample-Dicer-{version}-macOS-Universal-AU"),
        (f"Sample-Dicer-{version}-macOS-Universal-VST3.zip", f"Sample-Dicer-{version}-macOS-Universal-VST3"),
        (
            f"Sample-Dicer-{version}-macOS-Universal-Standalone.zip",
            f"Sample-Dicer-{version}-macOS-Universal-Standalone",
        ),
        (f"Sample-Dicer-{version}-Windows-x64.zip", f"Sample-Dicer-{version}-Windows-x64"),
        (f"Sample-Dicer-{version}-Windows-x64-VST3.zip", f"Sample-Dicer-{version}-Windows-x64-VST3"),
    ]


def run_gumroad(args: list[str]) -> str:
    """Invoke the gumroad CLI in non-interactive mode and return stdout."""
    cmd = ["gumroad", *args, "--non-interactive"]
    proc = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8")
    if proc.returncode != 0:
        raise RuntimeError(
            f"Command {' '.join(cmd)} failed with exit code {proc.returncode}:\n"
            f"STDOUT:\n{proc.stdout.strip()}\nSTDERR:\n{proc.stderr.strip()}"
        )
    return proc.stdout


def parse_json_output(raw: str, context: str) -> object:
    """Parse JSON from CLI output, raising a contextual error on failure."""
    try:
        return json.loads(raw)
    except json.JSONDecodeError as exc:
        raise RuntimeError(f"Failed to parse JSON from {context}: {exc}\nRaw:\n{raw[:1000]}") from exc


def find_target_page(pages: list[dict], page_id: str) -> dict:
    """Find the target rich-content page dict inside the content array."""
    for page in pages:
        if page.get("page_id") == page_id or page.get("id") == page_id:
            return page
    if len(pages) == 1:
        only = pages[0]
        if only.get("page_id") == page_id or only.get("id") == page_id:
            return only
    available = [(p.get("id"), p.get("page_id"), p.get("title")) for p in pages]
    raise RuntimeError(f"Rich content page {page_id!r} not found. Available pages: {available}")


def is_manual_group(node: dict, manual_folder: str, manual_folder_uid: str) -> bool:
    """Return True if node is the preserved Sample Dicer Manual folder."""
    if node.get("type") != "fileEmbedGroup":
        return False
    attrs = node.get("attrs") or {}
    return attrs.get("name") == manual_folder or attrs.get("uid") == manual_folder_uid


def is_release_group(
    node: dict,
    manual_folder: str,
    manual_folder_uid: str,
    release_folder_uid: str,
) -> bool:
    """Return True if node is a release fileEmbedGroup to replace."""
    if node.get("type") != "fileEmbedGroup":
        return False
    if is_manual_group(node, manual_folder, manual_folder_uid):
        return False
    attrs = node.get("attrs") or {}
    name = str(attrs.get("name") or "")
    return attrs.get("uid") == release_folder_uid or name.startswith("Sample Dicer ")


def count_file_embeds(group_node: dict) -> int:
    """Count fileEmbed children inside a fileEmbedGroup."""
    return sum(1 for child in (group_node.get("content") or []) if child.get("type") == "fileEmbed")


def has_published_version(
    page: dict,
    version: str,
    manual_folder: str,
    manual_folder_uid: str,
) -> tuple[bool, int]:
    """Check whether 'Sample Dicer <version>' already exists with >= 6 embeds."""
    target_name = f"Sample Dicer {version}"
    nodes = (page.get("description") or {}).get("content") or []
    for node in nodes:
        if node.get("type") != "fileEmbedGroup":
            continue
        if is_manual_group(node, manual_folder, manual_folder_uid):
            continue
        attrs = node.get("attrs") or {}
        if attrs.get("name") == target_name:
            count = count_file_embeds(node)
            return count >= 6, count
    return False, 0


def write_github_output(key: str, value: str) -> None:
    """Append key=value to GITHUB_OUTPUT when running inside GitHub Actions."""
    output_path = os.environ.get("GITHUB_OUTPUT")
    if not output_path:
        return
    with open(output_path, "a", encoding="utf-8", newline="\n") as fh:
        fh.write(f"{key}={value}\n")


def extract_product_files(product_payload: object) -> list[dict]:
    """Extract the product.files list from gumroad products view/update JSON."""
    if not isinstance(product_payload, dict):
        raise RuntimeError(f"Unexpected product payload type: {type(product_payload).__name__}")
    product = product_payload.get("product", product_payload)
    files = product.get("files")
    if not isinstance(files, list):
        raise RuntimeError("Product JSON does not contain a 'files' list")
    return files


def match_uploaded_files(
    new_files: list[dict],
    assets: list[tuple[str, str]],
) -> list[str]:
    """Map each expected (filename, display_name) to its newly uploaded file ID."""
    ordered_ids: list[str] = []
    used_ids: set[str] = set()

    for filename, display_name in assets:
        matches: list[dict] = []
        for entry in new_files:
            file_id = entry.get("id")
            if not file_id or file_id in used_ids:
                continue
            url_path = urllib.parse.urlparse(str(entry.get("url") or "")).path
            if url_path.endswith("/" + filename) or entry.get("name") == display_name:
                matches.append(entry)

        if not matches:
            available = [
                {
                    "id": f.get("id"),
                    "name": f.get("name"),
                    "url_tail": urllib.parse.urlparse(str(f.get("url") or "")).path.rsplit("/", 1)[-1],
                }
                for f in new_files
            ]
            raise RuntimeError(
                f"Could not match newly uploaded file for {filename!r} ({display_name!r}). "
                f"New files returned: {json.dumps(available)}"
            )

        chosen = matches[-1]
        chosen_id = str(chosen["id"])
        used_ids.add(chosen_id)
        ordered_ids.append(chosen_id)

    return ordered_ids


def build_updated_content(
    pages: list[dict],
    page_id: str,
    version: str,
    ordered_new_file_ids: list[str],
    manual_folder: str = DEFAULT_MANUAL_FOLDER,
    manual_folder_uid: str = DEFAULT_MANUAL_FOLDER_UID,
    release_folder_uid: str = DEFAULT_RELEASE_FOLDER_UID,
) -> list[dict]:
    """Return a deep-copied pages payload with the target page's release folder updated."""
    if len(ordered_new_file_ids) != 6:
        raise ValueError(f"Expected 6 file IDs, got {len(ordered_new_file_ids)}")

    updated_pages = copy.deepcopy(pages)
    page = find_target_page(updated_pages, page_id)
    description = page.setdefault("description", {"type": "doc", "content": []})
    old_nodes: list[dict] = list(description.get("content") or [])

    new_file_id_set = set(ordered_new_file_ids)
    root_embed_uids: dict[str, str] = {}
    existing_release_uid: str | None = None

    for node in old_nodes:
        if node.get("type") == "fileEmbed":
            attrs = node.get("attrs") or {}
            fid = attrs.get("id")
            uid = attrs.get("uid")
            if fid in new_file_id_set and isinstance(uid, str) and uid:
                root_embed_uids[fid] = uid
        elif existing_release_uid is None and is_release_group(
            node, manual_folder, manual_folder_uid, release_folder_uid
        ):
            uid = (node.get("attrs") or {}).get("uid")
            if isinstance(uid, str) and uid:
                existing_release_uid = uid

    release_uid = existing_release_uid or release_folder_uid
    new_release_group = {
        "type": "fileEmbedGroup",
        "attrs": {
            "uid": release_uid,
            "name": f"Sample Dicer {version}",
            "expandedByDefault": False,
        },
        "content": [
            {
                "type": "fileEmbed",
                "attrs": {
                    "id": file_id,
                    "uid": root_embed_uids.get(file_id, str(uuid.uuid4())),
                    "collapsed": False,
                },
            }
            for file_id in ordered_new_file_ids
        ],
    }

    new_nodes: list[dict] = []
    inserted_release = False

    for node in old_nodes:
        if is_manual_group(node, manual_folder, manual_folder_uid):
            new_nodes.append(node)
            continue

        if is_release_group(node, manual_folder, manual_folder_uid, release_folder_uid):
            if not inserted_release:
                new_nodes.append(new_release_group)
                inserted_release = True
            continue

        if node.get("type") == "fileEmbed":
            fid = (node.get("attrs") or {}).get("id")
            if fid in new_file_id_set:
                # Strip the loose root-level embeds appended by `gumroad products update --file`.
                continue

        new_nodes.append(node)

    if not inserted_release:
        manual_idx = next(
            (i for i, n in enumerate(new_nodes) if is_manual_group(n, manual_folder, manual_folder_uid)),
            None,
        )
        if manual_idx is not None:
            new_nodes.insert(manual_idx + 1, new_release_group)
        elif new_nodes and new_nodes[-1].get("type") == "paragraph" and not new_nodes[-1].get("content"):
            new_nodes.insert(len(new_nodes) - 1, new_release_group)
        else:
            new_nodes.append(new_release_group)

    if not new_nodes or new_nodes[-1].get("type") != "paragraph" or new_nodes[-1].get("content"):
        new_nodes.append({"type": "paragraph"})

    # Safety assertions before committing anything to Gumroad.
    manual_groups = [n for n in new_nodes if is_manual_group(n, manual_folder, manual_folder_uid)]
    if not manual_groups or count_file_embeds(manual_groups[0]) < 2:
        raise RuntimeError(
            "Safety check failed: Sample Dicer Manual folder is missing or has fewer than 2 files"
        )

    release_groups = [
        n
        for n in new_nodes
        if n.get("type") == "fileEmbedGroup"
        and (n.get("attrs") or {}).get("name") == f"Sample Dicer {version}"
    ]
    if len(release_groups) != 1:
        raise RuntimeError(f"Safety check failed: expected 1 release folder, found {len(release_groups)}")

    embed_ids = [
        (child.get("attrs") or {}).get("id")
        for child in (release_groups[0].get("content") or [])
        if child.get("type") == "fileEmbed"
    ]
    if embed_ids != ordered_new_file_ids:
        raise RuntimeError("Safety check failed: release folder fileEmbed IDs do not match uploaded files")

    description["content"] = new_nodes
    return updated_pages


def summarize_pages(pages: list[dict], page_id: str) -> list[dict]:
    """Build a compact summary of fileEmbedGroups on the target page."""
    page = find_target_page(pages, page_id)
    summary = []
    for node in (page.get("description") or {}).get("content") or []:
        if node.get("type") == "fileEmbedGroup":
            attrs = node.get("attrs") or {}
            summary.append(
                {
                    "name": attrs.get("name"),
                    "uid": attrs.get("uid"),
                    "files": count_file_embeds(node),
                }
            )
    return summary


def validate_local_assets(assets_dir: Path, assets: list[tuple[str, str]]) -> list[tuple[Path, str]]:
    """Verify all 6 expected release files exist and are non-empty."""
    resolved: list[tuple[Path, str]] = []
    missing: list[str] = []
    for filename, display_name in assets:
        path = assets_dir / filename
        if not path.is_file() or path.stat().st_size == 0:
            missing.append(str(path))
        else:
            resolved.append((path, display_name))
    if missing:
        raise FileNotFoundError(f"Missing or empty release assets:\n- " + "\n- ".join(missing))
    return resolved


def parse_args(argv: list[str]) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="Publish Sample Dicer release files to Gumroad.")
    parser.add_argument("--version", required=True, help="Release version (with or without leading 'v').")
    parser.add_argument("--assets-dir", help="Directory containing the 6 Sample Dicer release assets.")
    parser.add_argument("--product-id", default=DEFAULT_PRODUCT_ID, help="Gumroad product ID.")
    parser.add_argument("--page-id", default=DEFAULT_PAGE_ID, help="Gumroad rich content page ID.")
    parser.add_argument("--manual-folder", default=DEFAULT_MANUAL_FOLDER, help="Manual folder name to preserve.")
    parser.add_argument("--manual-folder-uid", default=DEFAULT_MANUAL_FOLDER_UID, help="Manual folder UID.")
    parser.add_argument("--release-folder-uid", default=DEFAULT_RELEASE_FOLDER_UID, help="Release folder UID.")
    parser.add_argument(
        "--force",
        action="store_true",
        help="Re-upload assets and rewrite content even if this version already exists.",
    )
    parser.add_argument(
        "--dry-run",
        action="store_true",
        help="Validate assets and rich content transform without uploading or mutating Gumroad.",
    )
    parser.add_argument(
        "--check-only",
        action="store_true",
        help="Only check if 'Sample Dicer <version>' is already published on Gumroad.",
    )
    return parser.parse_args(argv)


def main(argv: list[str]) -> int:
    args = parse_args(argv)
    version = args.version.strip().lstrip("v")
    if not VERSION_RE.match(version):
        print(f"Invalid version {args.version!r}; expected X.Y.Z", file=sys.stderr)
        return 2

    if not args.check_only and not args.assets_dir:
        print("--assets-dir is required unless --check-only is set", file=sys.stderr)
        return 2

    pages_raw = run_gumroad(["products", "content", "get", args.product_id])
    pages = parse_json_output(pages_raw, "gumroad products content get")
    if not isinstance(pages, list):
        raise RuntimeError(f"Expected list from content get, got {type(pages).__name__}")
    target_page = find_target_page(pages, args.page_id)

    published, existing_count = has_published_version(
        target_page, version, args.manual_folder, args.manual_folder_uid
    )
    if args.check_only:
        write_github_output("already_published", "true" if published else "false")
        if published:
            print(f"Gumroad already has 'Sample Dicer {version}' with {existing_count} files.")
        else:
            print(f"Gumroad does not yet have 'Sample Dicer {version}' (found {existing_count} files).")
        return 0

    if published and not args.force and not args.dry_run:
        write_github_output("already_published", "true")
        print(f"Gumroad already has 'Sample Dicer {version}' with {existing_count} files; skipping.")
        return 0

    write_github_output("already_published", "false")
    assets = expected_assets(version)
    resolved_assets = validate_local_assets(Path(args.assets_dir), assets)

    if args.dry_run:
        mock_ids = [f"dry-run-id-{idx + 1}" for idx in range(len(resolved_assets))]
        simulated = build_updated_content(
            pages,
            args.page_id,
            version,
            mock_ids,
            manual_folder=args.manual_folder,
            manual_folder_uid=args.manual_folder_uid,
            release_folder_uid=args.release_folder_uid,
        )
        summary = summarize_pages(simulated, args.page_id)
        print(f"[DRY RUN] Verified {len(resolved_assets)} local assets for version {version}.")
        print(f"[DRY RUN] Simulated rich content groups: {json.dumps(summary)}")
        return 0

    before_raw = run_gumroad(["products", "view", args.product_id, "--json"])
    before_payload = parse_json_output(before_raw, "gumroad products view (before upload)")
    before_file_ids = {str(f["id"]) for f in extract_product_files(before_payload) if f.get("id")}

    update_args = ["products", "update", args.product_id, "--page", args.page_id, "--json"]
    for path, display_name in resolved_assets:
        update_args.extend(["--file", str(path), "--file-name", display_name])

    print(f"Uploading {len(resolved_assets)} assets for Sample Dicer {version} to Gumroad...")
    run_gumroad(update_args)

    after_raw = run_gumroad(["products", "view", args.product_id, "--json"])
    after_payload = parse_json_output(after_raw, "gumroad products view (after upload)")
    after_files = extract_product_files(after_payload)
    new_files = [f for f in after_files if str(f.get("id") or "") not in before_file_ids]

    ordered_new_file_ids = match_uploaded_files(new_files, assets)

    refetched_pages_raw = run_gumroad(["products", "content", "get", args.product_id])
    refetched_pages = parse_json_output(refetched_pages_raw, "gumroad products content get (post-upload)")
    if not isinstance(refetched_pages, list):
        raise RuntimeError(f"Expected list from post-upload content get, got {type(refetched_pages).__name__}")

    updated_pages = build_updated_content(
        refetched_pages,
        args.page_id,
        version,
        ordered_new_file_ids,
        manual_folder=args.manual_folder,
        manual_folder_uid=args.manual_folder_uid,
        release_folder_uid=args.release_folder_uid,
    )

    with tempfile.NamedTemporaryFile(
        mode="w", suffix=".json", prefix="gumroad-content-", encoding="utf-8", delete=False
    ) as tmp:
        json.dump(updated_pages, tmp, indent=2)
        tmp.write("\n")
        tmp_path = Path(tmp.name)

    try:
        run_gumroad(["products", "content", "set", args.product_id, str(tmp_path), "--dry-run"])
        run_gumroad(["products", "content", "set", args.product_id, str(tmp_path), "--yes"])
    finally:
        tmp_path.unlink(missing_ok=True)

    verified_raw = run_gumroad(["products", "content", "get", args.product_id])
    verified_pages = parse_json_output(verified_raw, "gumroad products content get (verify)")
    if not isinstance(verified_pages, list):
        raise RuntimeError("Unexpected response from post-set verification")
    verified_page = find_target_page(verified_pages, args.page_id)
    ok, count = has_published_version(verified_page, version, args.manual_folder, args.manual_folder_uid)
    if not ok:
        raise RuntimeError(f"Verification failed after content set: found {count} files for Sample Dicer {version}")

    print(f"Published Sample Dicer {version} to Gumroad: {json.dumps(summarize_pages(verified_pages, args.page_id))}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
