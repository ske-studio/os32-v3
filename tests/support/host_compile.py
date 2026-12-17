"""Compile host probes in the isolated tree supplied by the check runner."""
import os
from pathlib import Path
import shutil
import subprocess


def build_probe(cc, flags, inputs, output, *, link_flags=()):
    cache = os.environ.get("CCACHE", shutil.which("ccache"))
    prefix = [cache, "compiler_check=content", "base_dir=", "sloppiness=", "hash_dir=true"] if cache else []
    objects = []
    for index, source in enumerate(inputs):
        suffix = Path(source).suffix
        if suffix == ".o":
            objects.append(source)
            continue
        obj = output.with_suffix(f".{index}.o")
        command = prefix if suffix == ".c" else []
        subprocess.run([*command, cc, *flags, "-c", source, "-o", obj], check=True)
        objects.append(obj)
    subprocess.run([cc, *flags, *objects, *link_flags, "-o", output], check=True)
