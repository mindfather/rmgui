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
# file) with STBTT_WORK hook calls added (marked "Automugen:" in the file);
# nothing defines STBTT_WORK, so every call expands to the header's own
# ((void)0) default and no build depends on them. Its implementation is
# compiled once, with STBTT_STATIC, in rmgui/core/font.c, so no stbtt_
# symbol leaves librmgui.a. vendor/stb/stb_image.h is stb_image v2.30 (MIT or
# public domain, license at the end of the file), upstream commit
# 013ac3beddff3dbffafd5177e7972067cd2b5083, file SHA-256
# 594c2fe35d49488b4382dbfaec8f98366defca819d916ac95becf3e75f4200b3,
# unmodified. Its implementation is compiled once, with STB_IMAGE_STATIC and
# only the PNG decoder, in rmgui/core/image.c, so no stbi_ symbol leaves
# librmgui.a.

# The version and ABI generation are spelled once, in rmgui/rmgui.h.

RMGUI_SRCS = \
    rmgui/core/version.c \
    rmgui/core/geom.c rmgui/core/fb.c \
    rmgui/core/mask.c rmgui/core/image.c \
    rmgui/core/gradient.c rmgui/core/rounded.c rmgui/core/image_fill.c \
    rmgui/core/draw.c rmgui/core/draw_shapes.c \
    rmgui/core/font.c rmgui/core/font_text.c rmgui/core/font_measure.c \
    rmgui/core/font_draw.c \
    rmgui/core/text.c \
    rmgui/core/style.c rmgui/core/style_builtin.c rmgui/core/style_resolve.c \
    rmgui/core/style_schema.c rmgui/core/style_decode.c \
    rmgui/core/style_kdl.c rmgui/core/style_encode.c rmgui/core/style_scheme.c \
    rmgui/core/style_palette.c rmgui/core/skin.c \
    rmgui/core/paint.c \
    rmgui/core/layout.c rmgui/core/layout_node.c rmgui/core/layout_text.c \
    rmgui/core/layout_measure.c rmgui/core/layout_arrange.c \
    rmgui/core/layout_snapshot.c rmgui/core/layout_query.c \
    rmgui/core/focus.c rmgui/core/scroll.c \
    rmgui/elements/button.c rmgui/elements/choice.c rmgui/elements/slider.c \
    rmgui/elements/image_button.c \
    rmgui/elements/list_row.c rmgui/elements/dropdown.c rmgui/elements/tab.c \
    rmgui/elements/field.c rmgui/elements/context_menu.c \
    rmgui/elements/window_frame.c rmgui/elements/dock.c \
    rmgui/elements/progress.c \
    rmgui/elements/chart_series.c rmgui/elements/chart_axis.c \
    rmgui/elements/chart_candles.c \
    rmgui/elements/chart_plot.c rmgui/elements/chart_spark.c \
    rmgui/effects/motion.c \
    rmgui/effects/element_motion.c \
    rmgui/effects/motion_store.c \
    rmgui/effects/layer.c \
    rmgui/effects/particle.c \
    rmgui/effects/backdrop.c \
    rmgui/effects/pattern.c rmgui/effects/emboss.c \
    rmgui/elements/chart_bars.c rmgui/elements/chart_flame.c \
    rmgui/elements/chart_heat.c
RMGUI_SRCS += rmgui/core/draw_ellipse.c rmgui/gpu/target_native_geometry.c
RMGUI_SRCS += rmgui/core/blur.c rmgui/gpu/target_native_effects.c

RMGUI_SRCS += rmgui/gpu/gpu_sokol.c
RMGUI_SRCS += rmgui/gpu/gpu_mesh.c
RMGUI_SRCS += rmgui/gpu/gpu_replay.c \
              rmgui/gpu/native_resources.c rmgui/gpu/native_atlas.c \
              rmgui/gpu/gpu_replay_backend.c rmgui/gpu/gpu_replay_encode.c \
              rmgui/gpu/gpu_replay_registry.c
RMGUI_SRCS += rmgui/gpu/gpu_replay_fx_destread.c \
              rmgui/gpu/gpu_replay_fx_destread_hooks.c
RMGUI_SRCS += rmgui/gpu/gpu_replay_fx_gradient.c \
              rmgui/gpu/gpu_replay_fx_rounded.c rmgui/gpu/gpu_replay_fx_layer_shadow.c
RMGUI_SRCS += rmgui/gpu/gpu_replay_fx_backdrop.c
RMGUI_SRCS += rmgui/gpu/gpu_cloud_orb.c
RMGUI_SRCS += rmgui/gpu/draw_target.c rmgui/gpu/draw_target_primitives.c \
              rmgui/gpu/draw_target_replay.c rmgui/gpu/target_composite.c \
              rmgui/gpu/target_layer.c rmgui/gpu/target_effects.c \
              rmgui/gpu/target_clip.c rmgui/gpu/target_shade.c

RMGUI_SRCS += rmgui/mesh/mesh_load.c rmgui/mesh/mesh_scene.c \
              rmgui/mesh/mesh_paint.c

# Native API inclusion is independent of the renderer-neutral replay store.
export RMGUI_NATIVE_GPU ?= 1
ifneq ($(RMGUI_NATIVE_GPU),0)
ifneq ($(RMGUI_NATIVE_GPU),1)
$(error RMGUI_NATIVE_GPU must be 0 or 1)
endif
endif
ifeq ($(RMGUI_NATIVE_GPU),1)
RMGUI_SRCS += rmgui/gpu/native_gpu.c rmgui/gpu/native_registry.c \
              rmgui/gpu/native_frame.c rmgui/gpu/native_batch.c rmgui/gpu/native_backend.c
RMGUI_SRCS += rmgui/gpu/native_text.c rmgui/gpu/native_gradient.c
RMGUI_SRCS += rmgui/gpu/native_image.c rmgui/gpu/native_sprites.c
RMGUI_SRCS += rmgui/gpu/native_geometry.c
RMGUI_SRCS += rmgui/gpu/native_effects.c rmgui/gpu/native_blur.c rmgui/gpu/native_layer.c
endif

# Installed flat as include/rmgui/<basename>.h whatever the source directory
# (basenames are unique); consumers include <rmgui/rmgui.h> or any single
# header below.
RMGUI_PUBLIC_HEADERS = \
    rmgui/rmgui.h \
    rmgui/core/geom.h rmgui/core/input.h rmgui/core/fb.h rmgui/core/draw.h \
    rmgui/core/mask.h rmgui/core/image.h \
    rmgui/core/gradient.h rmgui/core/rounded.h rmgui/core/image_fill.h \
    rmgui/core/font.h rmgui/core/text.h \
    rmgui/core/style.h rmgui/core/style_schema.h \
    rmgui/core/style_palette.h rmgui/core/skin.h \
    rmgui/core/scroll.h rmgui/core/layout.h \
    rmgui/core/focus.h rmgui/core/paint.h \
    rmgui/elements/button.h rmgui/elements/choice.h rmgui/elements/slider.h \
    rmgui/elements/image_button.h \
    rmgui/elements/list_row.h rmgui/elements/dropdown.h rmgui/elements/tab.h \
    rmgui/elements/field.h rmgui/elements/context_menu.h \
    rmgui/elements/window_frame.h rmgui/elements/dock.h \
    rmgui/elements/progress.h \
    rmgui/elements/chart_series.h rmgui/elements/chart_axis.h \
    rmgui/elements/chart_candles.h \
    rmgui/effects/motion.h \
    rmgui/effects/element_motion.h \
    rmgui/effects/motion_store.h \
    rmgui/effects/layer.h \
    rmgui/effects/particle.h \
    rmgui/effects/backdrop.h \
    rmgui/effects/pattern.h rmgui/effects/emboss.h \
    rmgui/elements/chart_bars.h rmgui/elements/chart_flame.h \
    rmgui/elements/chart_heat.h \
    rmgui/elements/chart_plot.h rmgui/elements/chart_spark.h

RMGUI_PUBLIC_HEADERS += rmgui/gpu/gpu_sokol.h
RMGUI_PUBLIC_HEADERS += rmgui/gpu/gpu_mesh.h
RMGUI_PUBLIC_HEADERS += rmgui/gpu/gpu_replay.h
RMGUI_PUBLIC_HEADERS += rmgui/gpu/native_gpu.h
RMGUI_PUBLIC_HEADERS += rmgui/gpu/gpu_cloud_orb.h
RMGUI_PUBLIC_HEADERS += rmgui/gpu/draw_target.h rmgui/gpu/target_font.h \
                        rmgui/gpu/target_composite.h rmgui/gpu/target_layer.h \
                        rmgui/gpu/target_scroll.h rmgui/gpu/target_effects.h
RMGUI_PUBLIC_HEADERS += rmgui/gpu/target_native_geometry.h
RMGUI_PUBLIC_HEADERS += rmgui/gpu/target_native_effects.h
RMGUI_PUBLIC_HEADERS += rmgui/mesh/mesh.h rmgui/mesh/mesh_paint.h
RMGUI_PUBLIC_HEADERS += rmgui/mesh/mesh_large.h rmgui/mesh/mesh_large_paint.h

# Implementation seams; never installed, never included by a consumer.
RMGUI_PRIVATE_HEADERS = \
    rmgui/core/layout_internal.h rmgui/core/style_internal.h \
    rmgui/core/font_internal.h rmgui/core/draw_math.h \
    rmgui/core/paint_internal.h rmgui/core/fb_internal.h
RMGUI_PRIVATE_HEADERS += rmgui/core/image_fill_internal.h
RMGUI_PRIVATE_HEADERS += rmgui/core/draw_internal.h \
                         rmgui/effects/backdrop_internal.h rmgui/gpu/target_clip.h \
                         rmgui/gpu/target_shade.h rmgui/gpu/target_substream_internal.h
RMGUI_PRIVATE_HEADERS += rmgui/gpu/target_native_effects_internal.h

RMGUI_PRIVATE_HEADERS += rmgui/gpu/gpu_sokol_glsl430_300es.h \
                         rmgui/gpu/gpu_sokol_glsl410_300es.h
RMGUI_PRIVATE_HEADERS += rmgui/gpu/gpu_mesh_glsl430_300es.h \
                         rmgui/gpu/gpu_mesh_glsl410_300es.h
RMGUI_PRIVATE_HEADERS += rmgui/gpu/gpu_replay_internal.h \
                         rmgui/gpu/gpu_replay_glsl430_300es.h \
                         rmgui/gpu/gpu_replay_glsl410_300es.h
RMGUI_PRIVATE_HEADERS += rmgui/gpu/gpu_replay_fx_destread.h \
                         rmgui/gpu/gpu_replay_fx_destread_shader.h
RMGUI_PRIVATE_HEADERS += rmgui/gpu/gpu_replay_fx_gradient_glsl430_300es.h \
                         rmgui/gpu/gpu_replay_fx_gradient_glsl410_300es.h \
                         rmgui/gpu/gpu_replay_fx_rounded_glsl430_300es.h \
                         rmgui/gpu/gpu_replay_fx_rounded_glsl410_300es.h \
                         rmgui/gpu/gpu_replay_fx_layer_shadow_glsl430_300es.h \
                         rmgui/gpu/gpu_replay_fx_layer_shadow_glsl410_300es.h
RMGUI_PRIVATE_HEADERS += rmgui/gpu/gpu_replay_fx_backdrop.h \
                         rmgui/gpu/gpu_replay_fx_backdrop_glsl430_300es.h \
                         rmgui/gpu/gpu_replay_fx_backdrop_glsl410_300es.h
RMGUI_PRIVATE_HEADERS += rmgui/gpu/gpu_cloud_orb_glsl430_300es.h \
                         rmgui/gpu/gpu_cloud_orb_glsl410_300es.h
RMGUI_PRIVATE_HEADERS += rmgui/mesh/mesh_render.h
RMGUI_PRIVATE_HEADERS += rmgui/gpu/native_resources.h
ifeq ($(RMGUI_NATIVE_GPU),1)
RMGUI_PRIVATE_HEADERS += rmgui/gpu/native_internal.h rmgui/gpu/native_frame.h
RMGUI_PRIVATE_HEADERS += rmgui/gpu/native_image.h
RMGUI_PRIVATE_HEADERS += rmgui/gpu/native_effects.h rmgui/gpu/native_blur.h
endif

# The KDL reader the style codec links (rmgui/core/style_kdl.c). Its headers
# are a build input only: no public rmgui header exposes a ckdl type.
CKDL_SRCS = \
    vendor/ckdl/src/bigint.c vendor/ckdl/src/compat.c \
    vendor/ckdl/src/parser.c vendor/ckdl/src/str.c \
    vendor/ckdl/src/tokenizer.c vendor/ckdl/src/utf8.c

# One compiler contract for every target and every unit, library or test.
RMGUI_CFLAGS = -std=c11 -Wall -Wextra -Werror -pedantic -O2
RMGUI_CPPFLAGS = -Irmgui -Irmgui/core -Irmgui/elements -Irmgui/effects \
                 -Irmgui/mesh -Irmgui/gpu \
                 -isystem vendor/stb -isystem vendor/ckdl/include

# The consumer link contract is `librmgui.a libckdl.a $(RMGUI_LDLIBS)`,
# after the consumer's own objects.
RMGUI_LDLIBS = -lm

# The wasm-eh profile: the same sources for emcc compiled with wasm
# exception handling, for consumers that lower their own setjmp/longjmp to
# wasm exceptions instead of JS invoke_* frames, which a JSPI (or any
# stack-switching) host cannot suspend across; the library itself uses
# neither setjmp nor longjmp. A codegen change, so it is a separate archive;
# its consumers compile with RMGUI_WASM_EH_CFLAGS
# and must link with RMGUI_WASM_EH_LDFLAGS.
RMGUI_WASM_EH_CFLAGS = -fwasm-exceptions
RMGUI_WASM_EH_LDFLAGS = -fwasm-exceptions -sSUPPORT_LONGJMP=wasm
