#!/usr/bin/env python3
"""Downloads and verifies the pinned third-party material.

Reads scripts/thirdparty.json (vault/CONTRACT.md, section 5). Archives go to
.cache/dl/, are checked by sha256 and extracted to .cache/src/<dir>; git
repositories are cloned to .cache/src/<dir> and checked out at their commit.
Extracted trees are never touched afterwards. When everything is present and
verifies, nothing touches the network.
"""

import argparse
import hashlib
import json
import os
import shutil
import subprocess
import sys
import tarfile
import urllib.request
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CONFIG = os.path.join(ROOT, "scripts", "thirdparty.json")
CACHE = os.path.join(ROOT, ".cache")
DL = os.path.join(CACHE, "dl")
SRC = os.path.join(CACHE, "src")


class FetchError(Exception):
    pass


def log(msg):
    print("fetch: " + msg, flush=True)


def sha256_of(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def stamp_path(entry):
    # The stamp lives next to the tree, never inside it.
    return os.path.join(SRC, "." + entry["dir"] + ".stamp")


def stamp_value(entry):
    if entry["kind"] == "git":
        return "git " + entry["commit"]
    value = "sha256 " + entry["sha256"] + " " + ",".join(entry.get("extract", []))
    # Zip trees extracted before their permission bits were kept are
    # extracted again (from .cache/dl, without network).
    if entry["url"].endswith(".zip"):
        value += " modes"
    return value


def is_done(entry):
    try:
        with open(stamp_path(entry)) as f:
            recorded = f.read().strip()
    except OSError:
        return False
    return recorded == stamp_value(entry) and os.path.isdir(os.path.join(SRC, entry["dir"]))


def write_stamp(entry):
    with open(stamp_path(entry), "w") as f:
        f.write(stamp_value(entry) + "\n")


def download(entry):
    name = os.path.basename(entry["url"])
    path = os.path.join(DL, name)
    if os.path.isfile(path):
        got = sha256_of(path)
        if got == entry["sha256"]:
            return path
        log("%s: cached file has sha256 %s, downloading again" % (name, got))
    part = path + ".part"
    log("downloading " + entry["url"])
    req = urllib.request.Request(entry["url"], headers={"User-Agent": "cincel-fetch/1"})
    try:
        with urllib.request.urlopen(req, timeout=120) as resp, open(part, "wb") as out:
            shutil.copyfileobj(resp, out, 1 << 20)
    except OSError as e:
        raise FetchError("%s: download failed: %s" % (entry["url"], e))
    got = sha256_of(part)
    if got != entry["sha256"]:
        os.unlink(part)
        raise FetchError("%s: sha256 mismatch: expected %s, got %s" % (name, entry["sha256"], got))
    os.replace(part, path)
    return path


def safe_member_path(name):
    """Rejects absolute paths and `..` components."""
    norm = os.path.normpath(name)
    if os.path.isabs(name) or norm == ".." or norm.startswith(".." + os.sep):
        raise FetchError("unsafe path in archive: " + name)
    return norm


def wanted(name, prefixes):
    """Whether an archive member (with its top-level directory) is selected."""
    if not prefixes:
        return True
    parts = name.split("/", 1)
    if len(parts) < 2:
        return False
    rest = parts[1].rstrip("/")
    for p in prefixes:
        p = p.rstrip("/")
        if rest == p or rest.startswith(p + "/") or p.startswith(rest + "/"):
            return True
    return False


def extract_tar(path, dest, prefixes):
    with tarfile.open(path, "r:*") as tf:
        members = []
        for m in tf:
            safe_member_path(m.name)
            if not (m.isreg() or m.isdir() or m.issym() or m.islnk()):
                continue
            # Without the "data" filter (Python < 3.12), refuse links that
            # could point outside the tree.
            if not hasattr(tarfile, "data_filter") and (m.issym() or m.islnk()) and (
                os.path.isabs(m.linkname) or ".." in m.linkname.split("/")
            ):
                raise FetchError("unsafe link in archive: %s -> %s" % (m.name, m.linkname))
            if wanted(m.name, prefixes):
                members.append(m)
        if hasattr(tarfile, "data_filter"):
            tf.extractall(dest, members=members, filter="data")
        else:
            tf.extractall(dest, members=members)


def extract_zip(path, dest, prefixes):
    with zipfile.ZipFile(path) as zf:
        names = []
        for n in zf.namelist():
            safe_member_path(n)
            if wanted(n, prefixes):
                names.append(n)
        zf.extractall(dest, members=names)
        # zipfile drops the permission bits; SQLite's configure and
        # autosetup scripts must stay executable. Only the bits recorded by
        # a Unix archiver are applied, and never set-id or sticky bits.
        for info in zf.infolist():
            mode = (info.external_attr >> 16) & 0o777
            if info.filename in names and info.create_system == 3 and mode and not info.is_dir():
                os.chmod(os.path.join(dest, info.filename), mode)


def fetch_archive(entry):
    archive = download(entry)
    final = os.path.join(SRC, entry["dir"])
    staging = os.path.join(SRC, "." + entry["dir"] + ".tmp")
    shutil.rmtree(staging, ignore_errors=True)
    if os.path.lexists(final):
        shutil.rmtree(final)
    os.makedirs(staging)
    log("extracting " + os.path.basename(archive))
    prefixes = entry.get("extract", [])
    if archive.endswith(".zip"):
        extract_zip(archive, staging, prefixes)
    else:
        extract_tar(archive, staging, prefixes)
    # A single top-level directory becomes the tree itself.
    top = os.listdir(staging)
    if len(top) == 1 and os.path.isdir(os.path.join(staging, top[0])):
        os.rename(os.path.join(staging, top[0]), final)
        os.rmdir(staging)
    else:
        os.rename(staging, final)
    write_stamp(entry)


def git(args, cwd):
    r = subprocess.run(["git"] + args, cwd=cwd, stdout=subprocess.PIPE,
                       stderr=subprocess.PIPE, universal_newlines=True)
    return r.returncode, r.stdout.strip(), r.stderr.strip()


def git_head(path):
    if not os.path.isdir(os.path.join(path, ".git")):
        return None
    code, out, _ = git(["rev-parse", "HEAD"], path)
    return out if code == 0 else None


def fetch_git(entry):
    final = os.path.join(SRC, entry["dir"])
    commit = entry["commit"]
    if git_head(final) == commit:
        write_stamp(entry)
        return
    staging = os.path.join(SRC, "." + entry["dir"] + ".tmp")
    shutil.rmtree(staging, ignore_errors=True)
    os.makedirs(staging)
    log("cloning %s at %s" % (entry["url"], commit))
    for args in (["init", "-q"], ["remote", "add", "origin", entry["url"]]):
        code, _, err = git(args, staging)
        if code != 0:
            raise FetchError("git %s: %s" % (" ".join(args), err))
    # Fetch the single commit; fall back to the whole history if the server
    # refuses to serve a commit by id.
    code, _, err = git(["fetch", "-q", "--depth", "1", "origin", commit], staging)
    if code != 0:
        code, _, err = git(["fetch", "-q", "origin"], staging)
        if code != 0:
            raise FetchError("%s: git fetch failed: %s" % (entry["url"], err))
    code, _, err = git(["-c", "advice.detachedHead=false", "checkout", "-q", commit], staging)
    if code != 0:
        raise FetchError("%s: cannot check out %s: %s" % (entry["url"], commit, err))
    head = git_head(staging)
    if head != commit:
        raise FetchError("%s: HEAD is %s, expected %s" % (entry["url"], head, commit))
    if os.path.lexists(final):
        shutil.rmtree(final)
    os.rename(staging, final)
    write_stamp(entry)


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("names", nargs="*", help="fetch only these entries")
    args = ap.parse_args()

    with open(CONFIG) as f:
        entries = json.load(f)["entries"]
    known = {e["name"] for e in entries}
    for n in args.names:
        if n not in known:
            print("fetch: unknown entry '%s'" % n, file=sys.stderr)
            return 2
    if args.names:
        entries = [e for e in entries if e["name"] in args.names]

    os.makedirs(DL, exist_ok=True)
    os.makedirs(SRC, exist_ok=True)
    failed = 0
    for e in entries:
        try:
            if e["kind"] == "git":
                # The commit check is local, so verified clones need no network.
                if not (is_done(e) and git_head(os.path.join(SRC, e["dir"])) == e["commit"]):
                    fetch_git(e)
            elif e["kind"] == "archive":
                archive = os.path.join(DL, os.path.basename(e["url"]))
                if not (is_done(e) and os.path.isfile(archive) and sha256_of(archive) == e["sha256"]):
                    fetch_archive(e)
            else:
                raise FetchError("unknown kind '%s'" % e["kind"])
            log("%s: ok" % e["name"])
        except (FetchError, OSError, tarfile.TarError, zipfile.BadZipFile) as err:
            failed += 1
            print("fetch: %s: %s" % (e["name"], err), file=sys.stderr)
    if failed:
        print("fetch: %d of %d entries failed" % (failed, len(entries)), file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
