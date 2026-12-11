#!/usr/bin/env python3
"""Port Zalos login/protocol compatibility fixes into Sen, then rebuild.

Only hunks touching login/protocol machinery are taken from upstream. For
each file the selected hunks are applied to the upstream BASE, then that
result is three-way merged against Sen's own copy. A conflicting merge
leaves the real tree untouched. UI, branding and feature changes stay out.

Usage: python3 scripts/auto-update-core.py [--check]
  --check  do the full dry run, but write nothing and do not rebuild
"""
import subprocess
import sys
import tempfile
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
VERSION_FILE = REPO / "scripts" / "core-synced-version"

# Only files that carry login/protocol compatibility logic.
CORE_FILES = (
    "src/core/network/zalo_session.cpp",
    "src/core/network/zalo_session.h",
    "src/core/network/zalo_crypto.cpp",
    "src/core/network/zalo_crypto.h",
    "src/core/network/zalo_api_client.cpp",
    "src/core/network/zalo_api_client.h",
)

# A hunk is taken only if it names login/protocol machinery. Deliberately
# narrow: broad words like "cookie" or "login(" drag in unrelated features.
COMPAT_TOKENS = (
    "serverInfoQuery", "requestServerInfo", "getServerInfo", "sp_mtn",
    "floatMenuPos", "dr_config", "m_drSupportMaintenance", "m_drBucketId",
    "loginUnavailable", "classifyLoginHttp", "kApiVersion", "kApiType",
    "ParamsEncryptor", "zcid", "getLoginInfo", "verifyClientInfo",
    "checkSession", "decodeRespAES", "encodeAES", "generateImei", "zpw_enk",
)


def die(msg):
    print("auto-update: " + msg, file=sys.stderr)
    sys.exit(1)


def run(args, cwd=REPO):
    return subprocess.run(args, cwd=cwd, text=True, capture_output=True, check=False)


def upstream_tip():
    fetch = run(["git", "fetch", "origin", "--tags", "--quiet"])
    if fetch.returncode:
        die("git fetch failed: " + fetch.stderr.strip())
    tip = run(["git", "rev-parse", "origin/main"])
    if tip.returncode:
        die("cannot resolve origin/main: " + tip.stderr.strip())
    return tip.stdout.strip()


def parse_diff(text):
    """Return [(path, header+preamble lines, [(header_line, body_lines)])]."""
    blocks, block, hunk = [], None, None
    for line in text.splitlines(keepends=True):
        if line.startswith("diff --git "):
            hunk = None
            block = {"head": [line], "hunks": []}
            blocks.append(block)
        if block is None:
            continue
        if line.startswith("diff --git "):
            block["path"] = line.split(" b/")[-1].strip()
        elif line.startswith("index ") or line.startswith("--- ") or line.startswith("+++ "):
            block["head"].append(line)
        elif line.startswith("@@"):
            hunk = {"head": line, "body": []}
            block["hunks"].append(hunk)
        elif hunk is not None:
            hunk["body"].append(line)
    return blocks


def select(blocks):
    """Per-file patches of compat hunks that Sen does not already carry."""
    patches, kept, skipped = {}, [], []
    for block in blocks:
        path = block.get("path")
        if not path:
            continue
        chosen = []
        for hunk in block["hunks"]:
            body = "".join(hunk["body"])
            if not any(t in hunk["head"] + body for t in COMPAT_TOKENS):
                continue
            label = f"{path}: {hunk['head'].split('@@')[-1].strip() or '(no context)'}"
            target = REPO / path
            added = [l[1:].strip() for l in hunk["body"]
                     if l.startswith("+") and not l.startswith("+++")
                     and len(l[1:].strip()) > 12]
            content = target.read_text(errors="ignore") if target.exists() else ""
            hits = sum(1 for line in added if line in content)
            if added and hits >= min(2, len(added)):
                skipped.append(label)
                continue
            chosen.append(hunk)
            kept.append(label)
        if chosen:
            patch = "".join(block["head"])
            for hunk in chosen:
                patch += hunk["head"] + "".join(hunk["body"])
            patches[path] = patch
    return patches, kept, skipped


def merge_patches(base, tip, patches, tmpdir):
    """Apply each selected hunk set to upstream base, 3-way merge with Sen."""
    merged = {}
    for path, patch in patches.items():
        work = Path(tmpdir) / path
        work.parent.mkdir(parents=True, exist_ok=True)
        base_blob = run(["git", "show", f"{base}:{path}"])
        if base_blob.returncode:
            die("cannot read upstream base for " + path)
        work.write_bytes(base_blob.stdout.encode())
        patch_file = Path(tmpdir) / (Path(path).name + ".patch")
        patch_file.write_text(patch)
        # git apply needs the file at its repo-relative path: run from tmpdir.
        applied = run(["git", "apply", "-p1", str(patch_file)], cwd=tmpdir)
        if applied.returncode:
            die("selected hunks do not apply to upstream base for " + path
                + ": " + applied.stderr.strip())
        theirs = work.read_bytes()
        ours = (REPO / path).read_bytes()
        tag = Path(path).name
        base_file = Path(tmpdir) / (tag + ".base")
        ours_file = Path(tmpdir) / (tag + ".ours")
        theirs_file = Path(tmpdir) / (tag + ".theirs")
        base_file.write_bytes(base_blob.stdout.encode())
        ours_file.write_bytes(ours)
        theirs_file.write_bytes(theirs)
        merge = run(["git", "merge-file", "-p", str(ours_file), str(base_file),
                     str(theirs_file)], cwd=tmpdir)
        if merge.returncode:
            die("compatibility hunks conflict with Sen's " + path
                + " (" + str(merge.returncode) + " conflict(s)); nothing changed")
        merged[path] = merge.stdout.encode()
    return merged


def main():
    check_only = "--check" in sys.argv[1:]
    base = VERSION_FILE.read_text().strip() if VERSION_FILE.exists() else "ad8e65d"
    tip = upstream_tip()
    print(f"auto-update: upstream {tip[:10]}, synced {base[:10]}")
    if base == tip:
        print("auto-update: core already up to date, nothing to do")
        return
    diff = run(["git", "diff", f"{base}..{tip}", "--", *CORE_FILES])
    if diff.returncode:
        die("git diff failed: " + diff.stderr.strip())
    patches, kept, skipped = select(parse_diff(diff.stdout))
    print(f"auto-update: {len(kept)} compatibility hunk(s) to port, "
          f"{len(skipped)} already present")
    for item in kept:
        print("  + " + item)
    for item in skipped:
        print("  = " + item + " (already in Sen)")
    if not patches:
        VERSION_FILE.write_text(tip + "\n")
        print("auto-update: no new core hunks; marked synced")
        return

    backups = {}
    with tempfile.TemporaryDirectory(prefix="sen-core-sync-") as tmp:
        merged = merge_patches(base, tip, patches, Path(tmp))
        if check_only:
            print("auto-update: --check, all hunks merge cleanly, no files changed")
            return
        for path, data in merged.items():
            backups[path] = (REPO / path).read_bytes()
            (REPO / path).write_bytes(data)
            print("auto-update: updated " + path)

    build = subprocess.run(["bash", str(REPO / "scripts" / "build-sen.sh")],
                           cwd=REPO, text=True)
    if build.returncode:
        for path, data in backups.items():
            (REPO / path).write_bytes(data)
        die("Sen rebuild failed after core update; Sen core restored, see build output above")
    VERSION_FILE.write_text(tip + "\n")
    print("auto-update: core synced to " + tip[:10] + "; Sen package rebuilt")


if __name__ == "__main__":
    main()
