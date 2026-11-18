#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
tool=${1:-build/tools/native-shader330}
cc=${2:-cc}
work=$(mktemp -d "${TMPDIR:-/tmp}/native-shader330.XXXXXX")
trap 'rm -rf "$work"' EXIT HUP INT TERM
flags='-std=c11 -Wall -Wextra -Werror -pedantic'
"$cc" $flags tests/native_shader330.c -o "$work/subset"
"$work/subset"
"$tool" --help > "$work/help"
grep -q 'std140' "$work/help"
printf '#version 330 core\nvoid main(){ bitCount(1u); }\n' > "$work/rejected.glsl"
if "$tool" --check-subset "$work/rejected.glsl" 2> "$work/rejected.log"; then
    echo 'FAIL accepted post-330 built-in' >&2; exit 1
fi
grep -q 'rejected.glsl:2:.*bitCount' "$work/rejected.log"
cat > "$work/vs.glsl" <<'EOF'
#version 410
layout(location = 0) out vec2 uv;
void main() {
    vec2 p=vec2(gl_VertexID==1 ? 3.0 : -1.0, gl_VertexID==2 ? 3.0 : -1.0);
    gl_Position=vec4(p,0.0,1.0); uv=p;
}
EOF
cat > "$work/fs.glsl" <<'EOF'
#version 410
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 color;
void main() { color=vec4(1.0,0.0,1.0,1.0)+vec4(uv*0.0,0.0,0.0); }
EOF
{
    for stage in vs fs; do
        size=$(wc -c < "$work/$stage.glsl")
        printf 'static const uint8_t fixture_%s_source_glsl410[%s] = {\n' "$stage" "$((size+1))"
        od -An -v -tx1 "$work/$stage.glsl" | tr -s '[:space:]' '\n' | while IFS= read -r hex; do
            [ -z "$hex" ] || printf '0x%s,' "$hex"
        done
        printf '0x00,\n};\n'
    done
    printf 'desc.vertex_func.source = (const char*)fixture_vs_source_glsl410;\n'
    printf 'desc.fragment_func.source = (const char*)fixture_fs_source_glsl410;\n'
} > "$work/fixture.h"
"$tool" --check-subset "$work/vs.glsl"
"$tool" "$work/fixture.h" "$work/fixture_glsl330.h"
"$tool" "$work/fixture.h" "$work/repeat.h"
cmp "$work/fixture_glsl330.h" "$work/repeat.h"
compile() {
    header=$1
    "$cc" $flags "-DRMGUI_SHADER330_HEADER=\"$header\"" tests/native_shader330_compile.c -o "$work/compile" -lEGL -lGL
    shift
    env LIBGL_ALWAYS_SOFTWARE=1 MESA_GL_VERSION_OVERRIDE=3.3 MESA_GLSL_VERSION_OVERRIDE=330 "$work/compile" "$@"
}
compile "$work/fixture_glsl330.h" --draw
# A request without the cap must not silently verify a newer context.
if env LIBGL_ALWAYS_SOFTWARE=1 MESA_GL_VERSION_OVERRIDE=4.1 MESA_GLSL_VERSION_OVERRIDE=410 "$work/compile" > "$work/wrong-version.log" 2>&1; then
    echo 'FAIL accepted a newer context as GL3.3 evidence' >&2; exit 1
fi
grep -q 'requires exactly OpenGL 3.3 core' "$work/wrong-version.log"
converted=0
blocked=0
for header in rmgui/gpu/native/*glsl410*.h rmgui/gpu/sokol/*glsl410*.h; do
    base=${header##*/}
    output="$work/${base%_glsl410_300es.h}_glsl330.h"
    if "$tool" "$header" "$output" 2> "$work/diagnostic"; then
        printf 'CONVERT %s\n' "$header"
        compile "$output"
        converted=$((converted+1))
    else
        printf 'BLOCK %s: ' "$header"
        cat "$work/diagnostic"
        [ ! -e "$output" ] || { echo 'FAIL wrote blocked shader output' >&2; exit 1; }
        blocked=$((blocked+1))
        # Existing exact shaders may require 4.x, but a parser failure is not a
        # language limitation and must never pass as an informational blocker.
        grep -q 'shader line .*forbidden or unsupported construct:' "$work/diagnostic"
    fi
done
[ "$converted" -gt 0 ] || { echo 'FAIL no committed shaders converted' >&2; exit 1; }
# Malformed headers, absent arrays and missing files fail without output.
printf 'static const uint8_t bad_source_glsl410[2] = {0x61,0x62,};\n' > "$work/bad.h"
for input in "$work/bad.h" "$work/help" "$work/missing.h"; do
    if "$tool" "$input" "$work/bad-output.h"; then echo 'FAIL invalid input accepted' >&2; exit 1; fi
    [ ! -e "$work/bad-output.h" ] || exit 1
done
printf 'native-shader330: %s committed headers converted and compiled on exact GL3.3 core; %s informational blockers; PASS\n' "$converted" "$blocked"
