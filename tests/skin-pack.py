"""Verify the skin source inventory and descriptors from an extracted release."""

import argparse
import hashlib
from pathlib import Path
import re
import stat


PROVIDERS = {"remix": "aero", "experience": "aero", "lion": "aqua"}
SHARED_ORIGINS = {
    "LICENSE": "LICENSE",
    "README.md": "tools/skins/README.md",
    "skin_art.h": "rmgui/core/skin/skin_art.h",
    "skin_source.h": "rmgui/core/skin/skin_source.h",
    "bake.c": "tools/skins/bake.c",
}
PROVIDER_INPUTS = {"artwork.c", "recipes.kdl", "light.kdl", "dark.kdl"}
REPOSITORY = "mindfather/rmgui"

# Read the versioned inventory records, not the descriptive policy nodes.
FILE_RECORD = re.compile(
    r'\s+file "(?P<path>[A-Za-z0-9./_-]+)" bytes=(?P<bytes>[0-9]+) '
    r'sha256="(?P<digest>[a-f0-9]{64})" license="BSD-3-Clause" '
    r'origin="(?P<origin>[A-Za-z0-9./_-]+)" change="(?P<change>[a-z]+(?:-[a-z]+)*)"'
)


def require(condition, path, message):
    if not condition:
        raise ValueError(f"{path}: {message}")


def inventory(directory, names):
    require(stat.S_ISDIR(directory.lstat().st_mode), directory, "not a regular directory")
    found = {path.name for path in directory.iterdir()}
    if found != names:
        raise ValueError(f"{directory}: unexpected members {sorted(found - names)}; "
                         f"missing members {sorted(names - found)}")


def read_file(path):
    mode = path.lstat().st_mode
    require(stat.S_ISREG(mode), path, "not a regular file")
    require(mode & 0o111 == 0, path, "executable bit set on a skin source file")
    contents = path.read_bytes()
    require(contents, path, "empty skin source file")
    return contents


def fingerprint(contents):
    return len(contents), hashlib.sha256(contents).hexdigest()


def records(path, provider, version, revision, abi):
    text = read_file(path).decode("utf-8")
    header, marker, inventory_text = text.partition("\nfiles {\n")
    require(marker and inventory_text.endswith("}\n"), path, "missing or malformed files block")
    require(not re.search(r"(?m)^\s*file\s", header), path, "file record outside files block")
    nodes = {}
    for line in header.splitlines():
        if line and not line[0].isspace():
            nodes.setdefault(line.partition(" ")[0], []).append(line)
    mandatory = (
        ("skin-pack", "skin-pack 2"),
        ("id", f'id "{provider}"'),
        ("upstream", f'upstream "RMGui" repository="{REPOSITORY}" id="{provider}" '
                     f'version="{version}" forgejo-commit="{revision}" abi={abi}'),
        ("authors", 'authors "RMGui authors"'),
        ("license", 'license "BSD-3-Clause" path="LICENSE"'),
        ("redistribution", "redistribution source=#true binary=#true modifications=#true"),
        ("artwork", f'artwork "{provider}/artwork.c" language="C11" '
                    'shared-art="skin_art.h" source-api="skin_source.h"'),
        ("recipes", f'recipes "{provider}/recipes.kdl" schema=3 scheme="{PROVIDERS[provider]}" '
                    'policy="nominal-tiers"'),
        ("baker", 'baker "bake.c"'),
    )
    for node, value in mandatory:
        require(nodes.get(node) == [value], path, f"missing, repeated or incorrect {node} record")
    variants = [
        f'variant "light" path="{provider}/light.kdl" schema=3 scheme="{PROVIDERS[provider]}"',
        f'variant "dark" path="{provider}/dark.kdl" schema=3 scheme="default"',
    ]
    require(sorted(nodes.get("variant", ())) == sorted(variants),
            path, "missing, repeated or incorrect style variant records")

    found = {}
    for line in inventory_text[:-2].splitlines():
        match = FILE_RECORD.fullmatch(line)
        require(match is not None, path, f"malformed file record: {line!r}")
        relative = match["path"]
        require(relative not in found, path, f"repeated file record for {relative!r}")
        found[relative] = int(match["bytes"]), match["digest"], match["origin"], match["change"]
    return found


def verify(root, version, revision, abi):
    inventory(root, SHARED_ORIGINS.keys() | PROVIDERS.keys())
    files = {name: fingerprint(read_file(root / name)) for name in SHARED_ORIGINS}
    for provider in PROVIDERS:
        directory = root / provider
        inventory(directory, PROVIDER_INPUTS | {"pack.kdl"})
        manifest = directory / "pack.kdl"
        origins = {
            **{name: (path, "verbatim") for name, path in SHARED_ORIGINS.items()},
            f"{provider}/artwork.c": (f"rmgui/core/skin/skin_builtin_{provider}.c", "verbatim"),
            f"{provider}/recipes.kdl": ("rmgui/core/skin/skin_source.h", "generated-nominal-declarations"),
            f"{provider}/light.kdl": ("rmgui/core/style/style_scheme.c", "authored-light-snapshot"),
            f"{provider}/dark.kdl": ("rmgui/core/style/style_builtin.c", "authored-dark-snapshot"),
        }
        declared = records(manifest, provider, version, revision, abi)
        # Check the exact POSIX names before opening any paths from the inventory.
        require(declared.keys() == origins.keys(), manifest,
                f"unexpected paths: {sorted(declared.keys() - origins.keys())}; "
                f"missing paths: {sorted(origins.keys() - declared.keys())}")
        for relative, provenance in origins.items():
            size, digest, source, change = declared[relative]
            require((source, change) == provenance, manifest, f"wrong upstream provenance for {relative!r}")
            actual = files[relative] if relative in files else fingerprint(read_file(root / relative))
            require(size == actual[0], manifest, f"size mismatch for {relative!r}")
            require(digest == actual[1], manifest, f"SHA-256 mismatch for {relative!r}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("skins_root", type=Path)
    parser.add_argument("version")
    parser.add_argument("source_commit")
    parser.add_argument("abi", type=int)
    args = parser.parse_args()
    try:
        verify(args.skins_root, args.version, args.source_commit, args.abi)
    except (OSError, ValueError) as error:
        parser.exit(1, f"skin-pack: {error}\n")


if __name__ == "__main__":
    main()
