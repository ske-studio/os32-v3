"""Check a docker image save without extracting untrusted paths onto the runner."""
import argparse
import base64
import gzip
import hashlib
import json
import os
import re
import tarfile
from pathlib import Path, PurePosixPath

BAD_PATH = re.compile(r"(?:^|/)(?:\.env|\.git|\.netrc|\.git-credentials|\.docker/config\.json|\.aws/(?:config|credentials)|\.config/containers/auth\.json|\.ssh/(?:id_[^/]+|config)|\.npmrc|\.license_accepted|ipaex[gm]\.ttf)(?:/|$)")
DOCKER_AUTH = re.compile(rb'"auths"\s*:\s*\{\s*"[^"]+"\s*:\s*\{\s*"(?:auth|identitytoken)"\s*:', re.I)
TOKEN = re.compile(rb"(?:gh[pousr]_[A-Za-z0-9]{36,}|github_pat_[A-Za-z0-9_]{60,})")
TOKEN_CONTENT_EXCEPTIONS = (
    # Official Rust distribution, false positive in run 47281114545 (2026-12-04).
    re.compile(r"opt/rustup/toolchains/(?!\.{1,2}/)[^/]+/lib/[^/]*\.so"),
)
BLOCK = 1 << 20


def credential_match(data, needles, *, scan_token=True):
    match = DOCKER_AUTH.search(data)
    if match:
        return "DOCKER_AUTH", match.start()
    if scan_token:
        match = TOKEN.search(data)
        if match:
            return "TOKEN", match.start()
    for value in needles:
        offset = data.find(value)
        if offset >= 0:
            return "needle", offset
    return None


def check(data, needles, digest, member_path, *, base_offset=0, source="content", scan_token=True):
    hit = credential_match(data, needles, scan_token=scan_token)
    if hit:
        rule, offset = hit
        display_path = ascii(member_path)
        if (credential_match(member_path.encode(errors="surrogateescape"), needles)
                or credential_match(display_path.encode(), needles)):
            display_path = "<suppressed>"
        raise ValueError("credential found in saved image (value suppressed): "
                         f"rule={rule} digest={digest} path={display_path} "
                         f"source={source} offset={base_offset + offset}")


def path(name):
    name = PurePosixPath(name)
    if name.is_absolute() or ".." in name.parts or BAD_PATH.search(str(name)):
        raise ValueError("forbidden archive path (value suppressed)")
    return "/" + "/".join(name.parts)


def layer_hash(archive, name):
    # docker save may contain an OCI gzip blob or an uncompressed layer.tar.
    with archive.extractfile(name) as stream:
        magic = stream.read(2)
        stream.seek(0)
        if magic == b"\x1f\x8b":
            with gzip.GzipFile(fileobj=stream) as raw:
                return hashlib.file_digest(raw, "sha256").hexdigest()
        return hashlib.file_digest(stream, "sha256").hexdigest()


def overlay(previous, added, removed, opaque):
    for parent in opaque:
        previous.difference_update({p for p in previous if p.startswith(parent + "/")})
    for name in removed:
        previous.difference_update({p for p in previous if p == name or p.startswith(name + "/")})
    previous.update(added)


def runtime_config(actual, parent):
    expected = dict(parent)
    expected["Labels"] = dict(parent.get("Labels") or {}, **{
        "org.opencontainers.image.source": "https://github.com/ske-studio/os32-v3",
        "org.opencontainers.image.revision": os.environ["GITHUB_SHA"],
    })
    env = dict(item.split("=", 1) for item in parent["Env"])
    env["RUSTUP_HOME"] = "/opt/rustup"
    env["PATH"] = "/opt/venv/bin:/opt/cargo/bin:/opt/cross/bin:" + env["PATH"]
    expected["Env"] = sorted(f"{k}={v}" for k, v in env.items())
    actual = dict(actual, Env=sorted(actual.get("Env", [])))
    # The inspect API includes empty defaults that the saved OCI config omits.
    fields = set(actual) | set(expected)
    for key in fields:
        if (actual.get(key) or None) != (expected.get(key) or None):
            raise ValueError(f"unexpected runtime config field {key}")


def runtime_history(history, inherited, roots, total):
    count = 0
    for entry in history:
        empty = entry.get("empty_layer", False)
        if count >= inherited:
            command = entry["created_by"].split()
            if not command:
                raise ValueError("missing runtime history instruction")
            if command[0] == "COPY":
                if len(command) < 3 or command[1] != command[2] or command[1] not in roots:
                    raise ValueError("unapproved COPY in image history")
            elif not empty or command[0] not in {"ARG", "LABEL", "ENV"}:
                raise ValueError("unapproved runtime history instruction")
        count += not empty
    if count != total:
        raise ValueError("incomplete image history")


def audit(args):
    needles = []
    password = os.getenv("REGISTRY_PASSWORD", "").encode()
    if password:
        pair = os.environ["GITHUB_ACTOR"].encode() + b":" + password
        needles = [password, base64.b64encode(pair), base64.b64encode(password)]
    overlap_size = max([512, *map(len, needles)])
    roots = Path(args.allow).read_text().splitlines()
    directory = Path(args.inventory)
    inventory = set((directory / "tool-paths").read_text().splitlines())
    base = set((directory / "base-paths").read_text().splitlines())
    packages = base.copy()
    with gzip.open(directory / "apt-changes.gz", "rt") as changes:
        for line in changes:
            operation, name = line[0], line[1:].rstrip("\n")
            if not name.startswith("/") or operation not in ("+", "-"):
                raise ValueError("malformed apt inventory")
            if operation == "+":
                packages.add(name)
            else:
                packages.remove(name)
    packages.add("/usr/share/doc/os32-ci/apt-changes.gz")
    if not all(r in inventory for r in roots) or any(
        not any(p == r or p.startswith(r + "/") for r in roots) for p in inventory
    ):
        raise ValueError("tool installer inventory differs from transfer allowlist")
    expected = inventory.copy()
    for p in inventory:
        expected.update(map(str, PurePosixPath(p).parents))
    transfers = expected.copy()
    expected.update(packages)
    parent, = json.loads(Path(args.packages).read_text())
    package_layers = parent["RootFS"]["Layers"]
    final = {"/"}
    skipped_token_files = 0
    with tarfile.open(args.archive) as saved:
        manifest, = json.load(saved.extractfile("manifest.json"))
        config = saved.extractfile(manifest["Config"]).read()
        if args.id != "sha256:" + hashlib.sha256(config).hexdigest():
            raise ValueError("inspection ID differs from saved image")
        check(config, needles, args.id, "config")  # includes Config.Env, labels and history
        config = json.loads(config)
        runtime_config(config["config"], parent["Config"])
        layers = config["rootfs"]["diff_ids"]
        runtime_history(config["history"], len(package_layers), roots, len(layers))
        if not package_layers or layers[:len(package_layers)] != package_layers:
            raise ValueError("runtime does not inherit the approved Ubuntu/apt transaction")
        for i, (name, digest) in enumerate(zip(manifest["Layers"], layers, strict=True)):
            if digest != "sha256:" + layer_hash(saved, name):
                raise ValueError("saved layer differs from image configuration")
            added, removed, opaque = set(), set(), set()
            with tarfile.open(fileobj=saved.extractfile(name), mode="r|*") as layer:
                for member in layer:
                    metadata = repr((member.name, member.linkname, member.pax_headers)).encode()
                    check(metadata, needles, digest, member.name, source="metadata")
                    if BAD_PATH.search(member.linkname):
                        raise ValueError("forbidden archive link (value suppressed)")
                    p = path(member.name)
                    parent, _, leaf = p.rpartition("/")
                    if leaf == ".wh..wh..opq":
                        opaque.add(parent)
                    elif leaf.startswith(".wh."):
                        removed.add(parent + "/" + leaf[4:])
                    else:
                        added.add(p)
                    if member.isfile():
                        skip_token = any(pattern.fullmatch(member.name)
                                         for pattern in TOKEN_CONTENT_EXCEPTIONS)
                        stream = layer.extractfile(member)
                        overlap = b""
                        offset = 0
                        while block := stream.read(BLOCK):
                            data = overlap + block
                            check(data, needles, digest, member.name,
                                  base_offset=offset - len(overlap), scan_token=not skip_token)
                            offset += len(block)
                            overlap = data[-overlap_size:]
                        if skip_token:
                            # The metadata scan above already checked the repr of the path.
                            print(f"skipped TOKEN content scan path={member.name!r}")
                            skipped_token_files += 1
            # A tar entry for a nested file may create its parent directories
            # implicitly even when no separate directory headers were emitted.
            for p in tuple(added):
                parent = p.rpartition("/")[0]
                while parent and parent not in added:
                    added.add(parent)
                    parent = parent.rpartition("/")[0]
            if i >= len(package_layers) and (removed or opaque or added - transfers):
                unexpected = sorted(added - transfers)
                raise ValueError(f"unexpected transfer layer paths/deletions: {unexpected[:30]}")
            overlay(final, added, removed, opaque)
            # packages adds one filesystem layer to the pinned base.
            for boundary, reference in ((len(package_layers) - 1, base), (len(package_layers), packages)):
                if i + 1 == boundary and final != reference:
                    raise ValueError(f"Ubuntu inventory extra={sorted(final-reference)[:30]} "
                                     f"missing={sorted(reference-final)[:30]}")
        if skipped_token_files:
            print(f"skipped TOKEN content scans files={skipped_token_files}")
        print(f"approved apt transaction added={len(packages-base)} deleted={len(base-packages)}")
        if final != expected:
            raise ValueError(f"rootfs extra={sorted(final-expected)[:30]} missing={sorted(expected-final)[:30]}")
        print(f"image ID {args.id}: config/history and {len(layers)} layers inspected; "
              f"rootfs paths={len(final)} extra=0 missing=0")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    for field in ("archive", "id", "packages", "allow", "inventory"):
        parser.add_argument(field)
    audit(parser.parse_args())
