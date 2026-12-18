"""Emit the versioned descriptors for the staged showcase skin source packs."""

import argparse
import hashlib
import json
from pathlib import Path
import re


REPOSITORY = "mindfather/rmgui"
SHARED = {
    "LICENSE": ("LICENSE", "verbatim"),
    "README.md": ("tools/skins/README.md", "verbatim"),
    "skin_art.h": ("rmgui/core/skin/skin_art.h", "verbatim"),
    "skin_source.h": ("rmgui/core/skin/skin_source.h", "verbatim"),
    "bake.c": ("tools/skins/bake.c", "verbatim"),
}
SCHEMES = {"remix": "aero", "experience": "aero", "lion": "aqua"}
STATES = '''states {
    priority "disabled" "selected" "pressed" "hover" "focused" "default" "normal"
    inactive "independent"
    missing "no state or part inheritance; caller may use its unskinned paint"
    selected-override "over pressed or hover only with a matching nine-patch and nonzero insets"
    selected-perimeter "pressed" "focused" "hover" limit=1 cap-logical-px=2
    note "The perimeter uses the matching inactive flag and leaves the selected interior untouched."
}
'''
PALETTES = {
    "remix": '''    baked "Material faces and stripes: panel-derived glass or metal, and accent gel for eligible fills and thumbs."
    baked-roles "background" "panel" "raised" "text" "border" "border-strong" "accent"
    dynamic-ramp "Content masks, including the body and ordinary list rows." low="border" high="background"
    dynamic-multiply "Caption glyph and scroll arrow masks." enabled="text" disabled="text-muted"
    dynamic-multiply "Shadow mask." role="border-strong"
''',
    "experience": '''    baked "Translucent glass chrome; widget faces, caption glyphs, arrow and choice marks, shadows, and the menu gutter."
    baked-roles "background" "panel" "raised" "text" "text-muted" "border" "border-strong" "accent" "focus"
    semantic-hue "active-close" degrees=4
    semantic-hue "progress-fill" degrees=125
    note "Semantic hues derive saturation and lightness from accent and panel. Dark glass is derived from text/background luminance."
    dynamic-ramp "Content masks except the baked context menu." low="border" high="background" field-hover-focus-low="focus"
''',
    "lion": '''    baked "Brushed chrome, Aqua capsules and glass widgets, card, highlights and choice marks."
    baked-roles "background" "panel" "raised" "text" "text-muted" "border" "border-strong" "accent" "focus"
    semantic-hue "close" degrees=4
    semantic-hue "minimize" degrees=54
    semantic-hue "maximize-restore" degrees=90
    note "Caption hues derive saturation and lightness from accent and panel; inactive controls use gray. Caption glyphs appear on hover, press or focus unless disabled."
    dynamic-ramp "Content masks, including the striped body; not the baked card." low="border" high="background" hover-focus-low="focus" body-low="border"
    dynamic-multiply "Caption glyph and scroll arrow masks." enabled="text" disabled="text-muted"
    dynamic-bevel "Shadow mask." edge-a="text" face="border-strong" edge-b="background"
''',
}
METRICS = {
    "remix": '''    standard-window policy="style-adjustable" family="classic" {
        style-metric "window.border-width" min=1 max=8
        style-metric "window.title-height" min=0 max=128
        style-metric "window.title-extra-height" min=0 max=32
        style-metric "window.title-button-size" min=8 max=48
        style-metric "window.close-size" "window.minimize-size" "window.maximize-size" min=0 max=48
        style-metric "window.title-button-gap" "window.title-button-margin-right" "window.title-button-bevel-width" min=0 max=16
        style-metric "window.close-gap" "window.minimize-gap" "window.maximize-gap" min=-1 max=16
        style-metric "window.controls-side" "window.title-alignment" "window.title-button-alignment" min=0 max=1
        style-metric "window.controls-order" min=0 max=5
        note "A per-control size of 0 or gap of -1 uses the shared style setting. Explicit sizes must fit twice the bevel width."
    }
''',
    "experience": '''    standard-window policy="fixed-artwork" family="glass" {
        frame border=6 title-height=24 title-height-basis="inside-top-border"
        title alignment="left" vertical="center-in-top-chrome"
        controls anchor="right" inset=6 gap=0 vertical="frame-top" order="from-anchor" {
            control "close" width=42 height=18
            control "maximize-restore" width=24 height=18
            control "minimize" width=24 height=18
        }
    }
''',
    "lion": '''    standard-window policy="fixed-artwork" family="brushed-metal" {
        frame border=5 title-height=24 title-height-basis="frame-top"
        title alignment="center-clamped" vertical="center-in-top-chrome"
        controls anchor="left" inset=8 gap=7 vertical="center-in-top-chrome" order="from-anchor" {
            control "close" width=14 height=14
            control "minimize" width=14 height=14
            control "maximize-restore" width=14 height=14
        }
    }
    recipe-mode "dropdown-patch" target="dropdown" part="face" well="right-inset"
''',
}


def quote(value):
    # All string values are printable ASCII, for which JSON quoting is KDL v2 quoting.
    return json.dumps(value)


def inputs(provider):
    prefix = f"rmgui/core/skin/skin_builtin_{provider}.c"
    return {
        **SHARED,
        f"{provider}/artwork.c": (prefix, "verbatim"),
        f"{provider}/recipes.kdl": ("rmgui/core/skin/skin_source.h", "generated-nominal-declarations"),
        f"{provider}/light.kdl": ("rmgui/core/style/style_scheme.c", "authored-light-snapshot"),
        f"{provider}/dark.kdl": ("rmgui/core/style/style_builtin.c", "authored-dark-snapshot"),
    }


def descriptor(provider, version, revision, abi, hashes):
    q = quote
    files = "".join(
        f"    file {q(path)} bytes={hashes[path][0]} sha256={q(hashes[path][1])}"
        f" license=\"BSD-3-Clause\" origin={q(origin)} change={q(change)}\n"
        for path, (origin, change) in inputs(provider).items()
    )
    return f'''skin-pack 2
id {q(provider)}
upstream "RMGui" repository={q(REPOSITORY)} id={q(provider)} version={q(version)} forgejo-commit={q(revision)} abi={abi}
authors "RMGui authors"
license "BSD-3-Clause" path="LICENSE"
redistribution source=#true binary=#true modifications=#true
notice "Retain the copyright, conditions and disclaimer in source; reproduce them in binary distribution materials. No endorsement without prior written permission."
provenance "Original procedural RMGui artwork, not extracted platform images. Authoring and runtime share the same construction rules; the release copies those sources and generates nominal declarations and full variant snapshots."
paths "POSIX paths relative to the extracted skins directory. File origins are paths relative to the upstream repository."
artwork "{provider}/artwork.c" language="C11" shared-art="skin_art.h" source-api="skin_source.h"
recipes "{provider}/recipes.kdl" schema=3 scheme={q(SCHEMES[provider])} policy="nominal-tiers"
variant "light" path="{provider}/light.kdl" schema=3 scheme={q(SCHEMES[provider])}
variant "dark" path="{provider}/dark.kdl" schema=3 scheme="default"
baker "bake.c"
sheets format="rgba8" storage="generated" {{
    slot "{provider}" nominal=100 native-min=50 native-max=124
    slot "{provider}-150" nominal=150 native-min=125 native-max=174
    slot "{provider}-200" nominal=200 native-min=175 native-max=400
    native-policy "Replace only the matching slot with the requested scale; keep slot names. Outside 50..400, generate nominal tiers."
    resolve-policy "First tier at or above the paint scale, else the largest tier; resample if it differs from the paint scale."
    geometry "Source rectangles and nine-patch insets in tier pixels. Recipes specify stretch, tile, and patch flags; use generated declarations when the native scale changes source geometry."
}}
{STATES}palette {{
    roles "Use a matching style snapshot for generation and painting. Regenerate when baked colours must change; paint-time mask roles do not require a rebake."
    identity-tint "None or opaque white preserves baked RGBA. Do not apply the palette again to already-colored material."
    dynamic-tint "Resolve role multiply, luminance ramp, or bevel stops at paint time only where declared. See recipes for exact per-part tint."
{PALETTES[provider]}}}
metrics units="logical-px" {{
    scale-rounding "For nonnegative lengths use floor((length * scale-percent + 50) / 100)."
    widget-metrics policy="style-adjustable" source="variant"
    note "Metric-only edits can reuse the sheets. Standard-window policy does not apply to cards."
    source-geometry policy="recipe-fixed-per-tier"
{METRICS[provider]}}}
files {{
{files}}}
'''


def emit(root, version, revision, abi):
    for directory in (root, *(root / provider for provider in SCHEMES)):
        if directory.is_symlink() or not directory.is_dir():
            raise ValueError(f"expected a staged directory: {directory}")
    paths = dict.fromkeys(path for provider in SCHEMES for path in inputs(provider))
    hashes = {}
    for relative in paths:
        path = root / relative
        if path.is_symlink() or not path.is_file():
            raise ValueError(f"expected a staged regular file: {path}")
        data = path.read_bytes()
        if not data:
            raise ValueError(f"staged input is empty: {path}")
        hashes[relative] = len(data), hashlib.sha256(data).hexdigest()
    outputs = {root / provider / "pack.kdl": descriptor(provider, version, revision, abi, hashes)
               for provider in SCHEMES}
    for path in outputs:
        if path.is_symlink() or (path.exists() and not path.is_file()):
            raise ValueError(f"expected a regular descriptor path: {path}")
    for path, contents in outputs.items():
        path.write_bytes(contents.encode("ascii"))
        path.chmod(0o644)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("skins_root", type=Path)
    parser.add_argument("version")
    parser.add_argument("source_commit")
    parser.add_argument("abi", type=int)
    args = parser.parse_args()
    if not re.fullmatch(r"[0-9]+\.[0-9]+\.[0-9]+(?:[-+][0-9A-Za-z.+-]+)?", args.version):
        parser.error("version must be an unprefixed release version")
    if not re.fullmatch(r"(?:[0-9a-f]{40}|[0-9a-f]{64})", args.source_commit):
        parser.error("source_commit must be a full lowercase Git object ID")
    if args.abi < 0:
        parser.error("abi must be nonnegative")
    try:
        emit(args.skins_root, args.version, args.source_commit, args.abi)
    except (OSError, ValueError) as error:
        parser.exit(1, f"skin-pack: {error}\n")


if __name__ == "__main__":
    main()
