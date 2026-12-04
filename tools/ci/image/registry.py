"""Resolve an OS32 GHCR tag; only an unambiguous authenticated 404 is a miss."""
import argparse
import base64
import hashlib
import json
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path
from urllib.parse import urlencode
from urllib.request import parse_http_list, parse_keqv_list

PACKAGE = "ske-studio/os32-ci"
INDEX_TYPES = ("application/vnd.oci.image.index.v1+json",
               "application/vnd.docker.distribution.manifest.list.v2+json")
MANIFEST_TYPES = ("application/vnd.oci.image.manifest.v1+json",
                  "application/vnd.docker.distribution.manifest.v2+json")
DIGEST = re.compile(r"sha256:[a-f0-9]{64}")


def request(url, headers=(), redirect=False):
    with tempfile.TemporaryDirectory() as tmp:
        head, body = Path(tmp, "headers"), Path(tmp, "body")
        cmd = ["curl", "-q", "--silent", "--show-error", "--proto", "=https", "--proto-redir",
               "=https", "--connect-timeout", "15", "--max-time", "90", "--retry", "2",
               "--dump-header", str(head), "--output", str(body), "--write-out", "%{http_code}"]
        if redirect:
            cmd.append("--location")  # curl strips Authorization on cross-host redirects
        cmd += ["--header", "@-", url]
        status = subprocess.check_output(cmd, input="".join(h + "\n" for h in headers).encode())
        fields = dict(line.split(": ", 1) for line in head.read_text().splitlines() if ": " in line)
        return int(status), {k.lower(): v for k, v in fields.items()}, body.read_bytes()


def error_codes(body):
    try:
        return {entry["code"] for entry in json.loads(body)["errors"]}
    except (ValueError, KeyError, TypeError):
        return set()


def classify(status, body):
    codes = error_codes(body)
    if status in (401, 403) or codes.intersection({"UNAUTHORIZED", "DENIED"}):
        return "denied"
    if status == 404 and codes in ({"NAME_UNKNOWN"}, {"MANIFEST_UNKNOWN"}):
        return next(iter(codes))
    return "error"


def verify(body, digest):
    if digest != "sha256:" + hashlib.sha256(body).hexdigest():
        raise ValueError("registry digest mismatch")
    return json.loads(body)


def lookup(package, tag, expected_config=None, *, authenticated=False):
    if not re.fullmatch(r"ske-studio/[a-z0-9]+(?:[._-][a-z0-9]+)*", package):
        raise ValueError("expected a ske-studio GHCR package")
    root = f"https://ghcr.io/v2/{package}"
    accept = "Accept: " + ", ".join(INDEX_TYPES + MANIFEST_TYPES)
    url = f"{root}/manifests/{tag}"
    status, headers, _ = request(url, [accept])
    challenge = headers.get("www-authenticate", "")
    if status != 401 or not challenge.lower().startswith("bearer "):
        raise ValueError(f"expected GHCR Bearer challenge, got HTTP {status}")
    params = parse_keqv_list(parse_http_list(challenge[7:]))
    if (params["realm"] != "https://ghcr.io/token" or params["service"] != "ghcr.io"
            or params["scope"] != f"repository:{package}:pull"):
        raise ValueError("unexpected GHCR token challenge")
    auth = []
    if authenticated:
        if not os.environ.get("REGISTRY_PASSWORD"):
            raise ValueError("missing publisher credential")
        pair = os.environ["GITHUB_ACTOR"] + ":" + os.environ["REGISTRY_PASSWORD"]
        auth = ["Authorization: Basic " + base64.b64encode(pair.encode()).decode()]
    query = urlencode({key: params[key] for key in ("service", "scope")})
    status, _, data = request(params["realm"] + "?" + query, auth)
    print(f"{package} token HTTP {status}", file=sys.stderr)
    if status != 200:
        result = classify(status, data)
        print(f"token codes={sorted(error_codes(data))} classification={result}, manifest not requested", file=sys.stderr)
        return ("denied" if result == "denied" else "error"), ""
    token = json.loads(data)["token"]
    if not re.fullmatch(r"[A-Za-z0-9._~+/=-]+", token):
        raise ValueError("invalid bearer token")
    bearer = "Authorization: Bearer " + token
    expected = tag if DIGEST.fullmatch(tag) else None
    for _ in range(2):
        status, headers, body = request(url, [accept, bearer])
        result = "found" if status == 200 else classify(status, body)
        codes = sorted(error_codes(body)) if status != 200 else []
        print(f"{package} manifest HTTP {status} codes={codes} classification={result}", file=sys.stderr)
        if status != 200:
            return ("error" if expected else result), ""
        digest = headers["docker-content-digest"]
        manifest = verify(body, digest)
        if expected and digest != expected:
            raise ValueError("child descriptor digest mismatch")
        media = manifest["mediaType"]
        if media in INDEX_TYPES and expected is None:
            children = [m["digest"] for m in manifest["manifests"]
                        if (m.get("platform", {}).get("os"), m.get("platform", {}).get("architecture"))
                        == ("linux", "amd64")]
            if len(children) != 1 or not DIGEST.fullmatch(children[0]):
                raise ValueError("expected one linux/amd64 descriptor")
            expected = children[0]
            url = f"{root}/manifests/{expected}"
            continue
        if media not in MANIFEST_TYPES:
            raise ValueError("unexpected manifest type")
        config = manifest["config"]["digest"]
        if expected_config and config != expected_config:
            raise ValueError("published config differs from inspected image ID")
        if not DIGEST.fullmatch(config):
            raise ValueError("invalid config digest")
        status, _, body = request(f"{root}/blobs/{config}", [bearer], redirect=True)
        if status != 200:
            raise ValueError(f"config HTTP {status}")
        cfg = verify(body, config)
        if (cfg["os"], cfg["architecture"]) != ("linux", "amd64"):
            raise ValueError("expected linux/amd64 config")
        size = sum(layer["size"] for layer in manifest["layers"])
        print(f"linux/amd64 {digest} compressed layer bytes={size}", file=sys.stderr)
        return "found", f"ghcr.io/{package}@{digest}"
    raise ValueError("nested image index")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("mode", choices=["probe", "publisher", "consumer"])
    parser.add_argument("tag")
    parser.add_argument("--expected-config")
    args = parser.parse_args()
    if args.mode == "probe":
        failures = []
        for name, package in [
            ("NAME_UNKNOWN", "ske-studio/os32-ci-probe-" + args.tag),
            ("MANIFEST_UNKNOWN", os.environ["PROBE_EXISTING"]),
            ("denied", os.environ["PROBE_DENIED"]),
        ]:
            try:
                result, _ = lookup(package, args.tag, authenticated=True)
            except (ValueError, KeyError, subprocess.CalledProcessError) as exc:
                result = f"probe error ({type(exc).__name__})"
            print(f"R3-P1 expected={name} observed={result}", file=sys.stderr)
            if result != name:
                failures.append(name)
        if failures:
            raise ValueError(f"R3-P1 failed {failures}. Hold automatic creation for PM.")
        return
    result, ref = lookup(PACKAGE, args.tag, args.expected_config, authenticated=args.mode == "publisher")
    accepted = {"found", "MANIFEST_UNKNOWN"}
    if args.mode == "publisher":
        anchor = os.environ.get("KNOWN_DIGEST")
        if anchor:
            if not DIGEST.fullmatch(anchor):
                raise ValueError("invalid PM-recorded linux/amd64 digest")
            if lookup(PACKAGE, anchor, authenticated=True) != ("found", f"ghcr.io/{PACKAGE}@{anchor}"):
                raise ValueError("could not verify existing package")
        else:
            accepted.add("NAME_UNKNOWN")
    if result not in accepted:
        raise ValueError(f"registry lookup failed: {result}")
    print(ref)


if __name__ == "__main__":
    main()
