# rmgui.mk — the one membership list of the RMGui library.
#
# Every archive builder (native, wasm) and every test link reads these lists;
# nothing else names a library source. Membership is explicit: a file present
# on disk but absent here is not part of the library, and a name here that is
# missing on disk fails the build. Paths are repository-relative.
#
# Provenance: rmgui/ and the test harness were imported from
# mindfather/automugen client/src/rmgui/ and client/tests/ at commit
# 514a7e2dcf31e9682df616df52f0597d3db745e8 (MIT, see LICENSE).
# vendor/ckdl is ckdl release 1.0, commit
# ec10c804452e4a6c010a4b7fd8745c6633cda3ab (MIT, vendor/ckdl/COPYING); only
# the reader modules are built, emitter.c is not vendored. Update by copying
# the same file set from a newer pinned ckdl tree. vendor/stb/stb_truetype.h
# is stb_truetype v1.26 (MIT or public domain, license at the end of the
# file) carrying Automugen's STBTT_WORK raster work-checkpoint hooks (marked
# "Automugen:" in the file); update by re-applying those hooks to the new
# single header. Its implementation is compiled once, with STBTT_STATIC, in
# rmgui/uifont.c, so no stbtt_ symbol leaves librmgui.a.

# The version and ABI generation are spelled once, in rmgui/rmgui.h.

# Library translation units: 31 imported units plus the version record.
RMGUI_SRCS = \
    rmgui/draw.c rmgui/draw_shapes.c rmgui/draw_sprite.c \
    rmgui/render.c \
    rmgui/uifont.c rmgui/uifont_text.c rmgui/uifont_measure.c \
    rmgui/uifont_draw.c \
    rmgui/ui_style.c rmgui/ui_style_builtin.c rmgui/ui_style_resolve.c \
    rmgui/ui_style_schema.c rmgui/ui_style_decode_core.c \
    rmgui/ui_style_kdl.c rmgui/ui_style_encode.c \
    rmgui/ui_widget.c rmgui/ui_widget_entry.c \
    rmgui/uk_kernel.c rmgui/uk_chrome.c rmgui/uk_package.c \
    rmgui/uk_node.c rmgui/uk_node_mutation.c rmgui/uk_controls.c \
    rmgui/uk_textflow.c rmgui/uk_textentry.c rmgui/uk_measure.c \
    rmgui/uk_arrange.c rmgui/uk_snapshot.c rmgui/uk_query.c \
    rmgui/uk_focus.c rmgui/uk_modal.c \
    rmgui/rmgui_version.c

# Installed as include/rmgui/<name>.h; consumers include <rmgui/rmgui.h> or
# any single header below.
RMGUI_PUBLIC_HEADERS = \
    rmgui/rmgui.h \
    rmgui/render.h rmgui/draw.h rmgui/uifont.h \
    rmgui/ui_style.h rmgui/ui_style_schema.h rmgui/ui_widget.h \
    rmgui/uk_kernel.h rmgui/uk_scroll.h rmgui/uk_controls.h \
    rmgui/uk_chrome.h rmgui/uk_textentry.h rmgui/uk_modal.h

# Implementation seams; never installed, never included by a consumer.
RMGUI_PRIVATE_HEADERS = \
    rmgui/uk_kernel_internal.h rmgui/ui_style_decode_internal.h \
    rmgui/uifont_internal.h rmgui/draw_math.h rmgui/font8x8.h

# The KDL reader the style codec links (rmgui/ui_style_kdl.c). Its headers
# are a build input only: no public rmgui header exposes a ckdl type.
CKDL_SRCS = \
    vendor/ckdl/src/bigint.c vendor/ckdl/src/compat.c \
    vendor/ckdl/src/parser.c vendor/ckdl/src/str.c \
    vendor/ckdl/src/tokenizer.c vendor/ckdl/src/utf8.c

# One compiler contract for every target and every unit, library or test.
RMGUI_CFLAGS = -std=c11 -Wall -Wextra -Werror -pedantic -O2
RMGUI_CPPFLAGS = -isystem vendor/stb -isystem vendor/ckdl/include

# The consumer link contract is `librmgui.a libckdl.a $(RMGUI_LDLIBS)`,
# after the consumer's own objects.
RMGUI_LDLIBS = -lm

# The wasm-eh profile: the same sources for emcc with setjmp/longjmp lowered
# to wasm exception handling instead of JS invoke_* frames, which a JSPI
# (or any stack-switching) host cannot suspend across. A codegen change, so
# it is a separate archive; its consumers compile with RMGUI_WASM_EH_CFLAGS
# and must link with RMGUI_WASM_EH_LDFLAGS.
RMGUI_WASM_EH_CFLAGS = -fwasm-exceptions
RMGUI_WASM_EH_LDFLAGS = -fwasm-exceptions -sSUPPORT_LONGJMP=wasm
