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
# compiled once, with STBTT_STATIC, in rmgui/core/text/font.c, so no stbtt_
# symbol leaves librmgui.a. vendor/stb/stb_image.h is stb_image v2.30 (MIT or
# public domain, license at the end of the file), upstream commit
# 013ac3beddff3dbffafd5177e7972067cd2b5083, upstream file SHA-256
# 594c2fe35d49488b4382dbfaec8f98366defca819d916ac95becf3e75f4200b3.
# Local guards omit PNG/zlib declarations when those decoders are disabled.
# Implementations use STB_IMAGE_STATIC in rmgui/core/image/image.c (PNG) and
# rmgui/codecs/image_jpeg.c (JPEG), so no stbi_ symbol leaves librmgui.a.

# The version and ABI generation are spelled once, in rmgui/rmgui.h.

# ---------------------------------------------------------------- modules
#
# The library is a set of modules. A module is a named group of sources and
# headers with a declared dependency list; every library source and every
# installed header belongs to exactly one module. The modules form a DAG, and
# `make check-modules` fails when a module's objects call anything defined in
# a module outside its declared dependencies, when a dependency is missing,
# or when a module is not in the list below.
#
# A consumer pays only for what it calls: librmgui.a is an archive of one
# object per source, so a linker takes only the members a program refers to
# (and, with -ffunction-sections and the target's size_link_flags, only the
# functions). A source consumer may also build a subset:
#
#     make native RMGUI_SELECT="base text render"
#
# builds an archive and installs headers for exactly those modules; the
# selection must be closed under the declared dependencies. No module changes
# the layout of any type another module declares and no #ifdef selects a
# struct member, so every selection is the same ABI and a program built
# against the full package links against any archive holding the modules it
# uses.
#
# A module declares, with <m> its name:
#   RMGUI_MOD_<m>_SRCS     library sources
#   RMGUI_MOD_<m>_HEADERS  installed headers (flat include/rmgui/<name>.h)
#   RMGUI_MOD_<m>_PRIVATE  implementation headers; never installed
#   RMGUI_MOD_<m>_DEPS     modules this one calls or includes
#   RMGUI_MOD_<m>_EXTERNAL external libraries its objects may call: ckdl
# New modules live in modules.d/<m>.mk, which appends <m> to RMGUI_MODULES
# and defines the variables above; the modules below are the original set.

RMGUI_MODULES =

# Geometry, input events, the CPU framebuffer, blended primitives, coverage
# masks, gradients and rounded strokes: everything that touches pixels
# without fonts, styles or layout.
RMGUI_MODULES += base
RMGUI_MOD_base_SRCS = \
    rmgui/core/version.c rmgui/core/geom.c rmgui/core/fb.c \
    rmgui/core/draw/mask.c rmgui/core/draw/gradient.c rmgui/core/draw/rounded.c \
    rmgui/core/draw/draw.c rmgui/core/draw/draw_shapes.c rmgui/core/draw/draw_ellipse.c \
    rmgui/core/draw/blur.c
RMGUI_MOD_base_HEADERS = \
    rmgui/core/geom.h rmgui/core/input.h rmgui/core/fb.h rmgui/core/draw/draw.h \
    rmgui/core/draw/mask.h rmgui/core/draw/gradient.h rmgui/core/draw/rounded.h
RMGUI_MOD_base_PRIVATE = \
    rmgui/core/fb_internal.h rmgui/core/draw/draw_math.h rmgui/core/draw/draw_internal.h
RMGUI_MOD_base_DEPS =

# Easing, tweens, springs, waves, noise: pure functions of time.
RMGUI_MODULES += motion
RMGUI_MOD_motion_SRCS = rmgui/effects/motion/motion.c
RMGUI_MOD_motion_HEADERS = rmgui/effects/motion/motion.h
RMGUI_MOD_motion_PRIVATE =
RMGUI_MOD_motion_DEPS =

# The bytes-in font, measuring and the bounded paragraph line breaker.
RMGUI_MODULES += text
RMGUI_MOD_text_SRCS = \
    rmgui/core/text/font.c rmgui/core/text/font_text.c rmgui/core/text/font_measure.c \
    rmgui/core/text/text.c
RMGUI_MOD_text_HEADERS = rmgui/core/text/font.h rmgui/core/text/text.h
RMGUI_MOD_text_PRIVATE = rmgui/core/text/font_internal.h rmgui/core/text/font_cache_internal.h
RMGUI_MOD_text_DEPS = base

# The paint-target IR and everything it replays: record and CPU targets,
# glyph drawing, image fills, layers, particles, backdrops, emboss. These
# are one module because replay calls each painter and the painters draw
# through targets.
RMGUI_MODULES += render
RMGUI_MOD_render_SRCS = \
    rmgui/gpu/target/draw_target.c rmgui/gpu/target/draw_target_primitives.c \
    rmgui/gpu/target/draw_target_replay.c rmgui/gpu/target/target_composite.c \
    rmgui/gpu/target/target_layer.c rmgui/gpu/target/target_effects.c \
    rmgui/gpu/target/target_clip.c rmgui/gpu/target/target_shade.c \
    rmgui/gpu/target/target_native_geometry.c rmgui/gpu/target/target_native_effects.c \
    rmgui/gpu/target/target_contours.c \
    rmgui/core/image/image_fill.c rmgui/core/text/font_draw.c \
    rmgui/effects/layer.c rmgui/effects/particle.c rmgui/effects/backdrop.c \
    rmgui/effects/emboss.c
RMGUI_MOD_render_HEADERS = \
    rmgui/gpu/target/draw_target.h rmgui/gpu/target/target_font.h \
    rmgui/gpu/target/target_composite.h rmgui/gpu/target/target_layer.h \
    rmgui/gpu/target/target_scroll.h rmgui/gpu/target/target_effects.h \
    rmgui/gpu/target/target_native_geometry.h rmgui/gpu/target/target_native_effects.h \
    rmgui/core/image/image_fill.h rmgui/effects/layer.h rmgui/effects/particle.h \
    rmgui/effects/backdrop.h rmgui/effects/emboss.h
RMGUI_MOD_render_PRIVATE = \
    rmgui/core/image/image_fill_internal.h rmgui/effects/backdrop_internal.h \
    rmgui/gpu/target/target_clip.h rmgui/gpu/target/target_shade.h \
    rmgui/gpu/target/target_hsv.h \
    rmgui/gpu/target/target_source_internal.h \
    rmgui/gpu/target/target_substream_internal.h \
    rmgui/gpu/target/target_contours.h \
    rmgui/gpu/target/target_native_effects_internal.h
RMGUI_MOD_render_DEPS = base motion text

# Tileable drawn patterns.
RMGUI_MODULES += pattern
RMGUI_MOD_pattern_SRCS = rmgui/effects/pattern.c
RMGUI_MOD_pattern_HEADERS = rmgui/effects/pattern.h
RMGUI_MOD_pattern_PRIVATE =
RMGUI_MOD_pattern_DEPS = base

# PNG decoding and painting a decoded image the way the layout kernel placed
# its node.
RMGUI_MODULES += image
RMGUI_MOD_image_SRCS = rmgui/core/image/image.c
RMGUI_MOD_image_HEADERS = rmgui/core/image/image.h
RMGUI_MOD_image_PRIVATE =
RMGUI_MOD_image_DEPS = base render layout

# Front-end-neutral style snapshots, schema, resolution, schemes and palettes.
RMGUI_MODULES += style
RMGUI_MOD_style_SRCS = \
    rmgui/core/style/style.c rmgui/core/style/style_builtin.c rmgui/core/style/style_resolve.c \
    rmgui/core/style/style_schema.c rmgui/core/style/style_scheme.c \
    rmgui/core/style/style_palette.c rmgui/core/style/style_ext.c rmgui/core/style/style_skin_data.c
RMGUI_MOD_style_HEADERS = \
    rmgui/core/style/style.h rmgui/core/style/style_schema.h rmgui/core/style/style_palette.h \
    rmgui/core/style/style_ext.h
RMGUI_MOD_style_PRIVATE = rmgui/core/style/style_internal.h
RMGUI_MOD_style_DEPS = base text

# Skins: nine-patch and tile art bound to style classes.
RMGUI_MODULES += skin
RMGUI_MOD_skin_SRCS = rmgui/core/skin/skin.c
RMGUI_MOD_skin_HEADERS = rmgui/core/skin/skin.h
RMGUI_MOD_skin_PRIVATE =
RMGUI_MOD_skin_DEPS = base render style recipe
RMGUI_MOD_skin_EXTERNAL = ckdl

# The built-in skins.
RMGUI_MODULES += skin_builtin
RMGUI_MOD_skin_builtin_SRCS = \
    rmgui/core/skin/skin_builtin.c rmgui/core/skin/skin_builtin_experience.c \
    rmgui/core/skin/skin_builtin_lion.c rmgui/core/skin/skin_builtin_flat_hairline.c \
    rmgui/core/skin/skin_builtin_remix.c
RMGUI_MOD_skin_builtin_HEADERS = rmgui/core/skin/skin_builtin.h
RMGUI_MOD_skin_builtin_PRIVATE = \
    rmgui/core/skin/skin_builtin_internal.h rmgui/core/skin/skin_art_internal.h
RMGUI_MOD_skin_builtin_DEPS = base skin style

# The element-agnostic painters (face box model, clipped text, paragraphs)
# and scroll state with its scrollbar.
RMGUI_MODULES += ui
RMGUI_MOD_ui_SRCS = rmgui/core/draw/paint.c rmgui/core/scroll.c
RMGUI_MOD_ui_HEADERS = rmgui/core/draw/paint.h rmgui/core/scroll.h rmgui/core/ui_context.h
RMGUI_MOD_ui_PRIVATE = rmgui/core/draw/paint_internal.h rmgui/core/ui_internal.h
RMGUI_MOD_ui_DEPS = base text render style skin

# The retained layout kernel and keyboard focus over its published tree.
RMGUI_MODULES += layout
RMGUI_MOD_layout_SRCS = \
    rmgui/core/layout/layout.c rmgui/core/layout/layout_node.c rmgui/core/layout/layout_text.c \
    rmgui/core/layout/layout_measure.c rmgui/core/layout/layout_arrange.c \
    rmgui/core/layout/layout_snapshot.c rmgui/core/layout/layout_query.c rmgui/core/layout/focus.c
RMGUI_MOD_layout_HEADERS = rmgui/core/layout/layout.h rmgui/core/layout/focus.h rmgui/core/layout/a11y_types.h
RMGUI_MOD_layout_PRIVATE = rmgui/core/layout/layout_internal.h
RMGUI_MOD_layout_DEPS = base motion text render style skin ui

# Per-element modules: each is one element's state, geometry, painter and
# input function.
define rmgui_element
RMGUI_MODULES += $(1)
RMGUI_MOD_$(1)_SRCS = $(2)
RMGUI_MOD_$(1)_HEADERS = $(3)
RMGUI_MOD_$(1)_PRIVATE =
RMGUI_MOD_$(1)_DEPS = $(4)
endef
RMGUI_ELEMENT_DEPS = base text render style skin ui
$(eval $(call rmgui_element,button,rmgui/elements/button.c,rmgui/elements/button.h,$(RMGUI_ELEMENT_DEPS)))
$(eval $(call rmgui_element,image_button,rmgui/elements/image_button.c,rmgui/elements/image_button.h,$(RMGUI_ELEMENT_DEPS) button))
$(eval $(call rmgui_element,choice,rmgui/elements/choice.c,rmgui/elements/choice.h,$(RMGUI_ELEMENT_DEPS)))
$(eval $(call rmgui_element,slider,rmgui/elements/slider.c,rmgui/elements/slider.h,$(RMGUI_ELEMENT_DEPS)))
RMGUI_MOD_slider_PRIVATE = rmgui/elements/slider_internal.h
$(eval $(call rmgui_element,list_row,rmgui/elements/model/list_row.c,rmgui/elements/model/list_row.h,$(RMGUI_ELEMENT_DEPS)))
$(eval $(call rmgui_element,dropdown,rmgui/elements/dropdown.c,rmgui/elements/dropdown.h,$(RMGUI_ELEMENT_DEPS) list_row))
$(eval $(call rmgui_element,tab,rmgui/elements/tab.c,rmgui/elements/tab.h,$(RMGUI_ELEMENT_DEPS)))
$(eval $(call rmgui_element,field,rmgui/elements/field.c,rmgui/elements/field.h,$(RMGUI_ELEMENT_DEPS) host))
$(eval $(call rmgui_element,context_menu,rmgui/elements/context_menu.c,rmgui/elements/context_menu.h,$(RMGUI_ELEMENT_DEPS)))
$(eval $(call rmgui_element,window_frame,rmgui/elements/window_frame.c,rmgui/elements/window_frame.h,$(RMGUI_ELEMENT_DEPS)))
$(eval $(call rmgui_element,progress,rmgui/elements/progress.c,rmgui/elements/progress.h,$(RMGUI_ELEMENT_DEPS)))
$(eval $(call rmgui_element,section,rmgui/elements/section.c,rmgui/elements/section.h,$(RMGUI_ELEMENT_DEPS)))
$(eval $(call rmgui_element,dock,rmgui/elements/dock.c,rmgui/elements/dock.h,base))
$(eval $(call rmgui_element,charts,rmgui/elements/chart/chart_series.c rmgui/elements/chart/chart_axis.c rmgui/elements/chart/chart_candles.c rmgui/elements/chart/chart_plot.c rmgui/elements/chart/chart_spark.c rmgui/elements/chart/chart_bars.c rmgui/elements/chart/chart_flame.c rmgui/elements/chart/chart_heat.c,rmgui/elements/chart/chart_series.h rmgui/elements/chart/chart_axis.h rmgui/elements/chart/chart_candles.h rmgui/elements/chart/chart_bars.h rmgui/elements/chart/chart_flame.h rmgui/elements/chart/chart_heat.h rmgui/elements/chart/chart_plot.h rmgui/elements/chart/chart_spark.h,$(RMGUI_ELEMENT_DEPS)))

# Standard state/config views for the base action and value controls.
$(eval $(call rmgui_element,widgets,rmgui/elements/ui.c,rmgui/elements/ui.h,$(RMGUI_ELEMENT_DEPS) button choice slider))

# One element's authored interaction motion (hover glow, press pop, drag
# lift, shakes), the store that keys them for immediate-mode hosts.
RMGUI_MODULES += element_motion
RMGUI_MOD_element_motion_SRCS = \
    rmgui/effects/motion/element_motion.c rmgui/effects/motion/motion_store.c
RMGUI_MOD_element_motion_HEADERS = \
    rmgui/effects/motion/element_motion.h rmgui/effects/motion/motion_store.h
RMGUI_MOD_element_motion_PRIVATE =
RMGUI_MOD_element_motion_DEPS = base motion render style

# Host-owned sokol_gfx passes: the compositor, the retained cel meshes and the
# volume renderer. Each is optional and outside the umbrella header.
RMGUI_MODULES += gpu_sokol
RMGUI_MOD_gpu_sokol_SRCS = rmgui/gpu/sokol/gpu_sokol.c
RMGUI_MOD_gpu_sokol_HEADERS = rmgui/gpu/sokol/gpu_sokol.h
RMGUI_MOD_gpu_sokol_PRIVATE = \
    rmgui/gpu/sokol/gpu_sokol_glsl430_300es.h rmgui/gpu/sokol/gpu_sokol_glsl410_300es.h
RMGUI_MOD_gpu_sokol_DEPS = base
RMGUI_MODULES += gpu_mesh
RMGUI_MOD_gpu_mesh_SRCS = rmgui/gpu/sokol/gpu_mesh.c
RMGUI_MOD_gpu_mesh_HEADERS = rmgui/gpu/sokol/gpu_mesh.h
RMGUI_MOD_gpu_mesh_PRIVATE = \
    rmgui/gpu/sokol/gpu_mesh_glsl430_300es.h rmgui/gpu/sokol/gpu_mesh_glsl410_300es.h
RMGUI_MOD_gpu_mesh_DEPS = base
RMGUI_MODULES += gpu_cloud_orb
RMGUI_MOD_gpu_cloud_orb_SRCS = rmgui/gpu/sokol/gpu_cloud_orb.c
RMGUI_MOD_gpu_cloud_orb_HEADERS = rmgui/gpu/sokol/gpu_cloud_orb.h
RMGUI_MOD_gpu_cloud_orb_PRIVATE = \
    rmgui/gpu/sokol/gpu_cloud_orb_glsl430_300es.h rmgui/gpu/sokol/gpu_cloud_orb_glsl410_300es.h
RMGUI_MOD_gpu_cloud_orb_DEPS = base

# The native GPU resource store, in every build, and the native GPU frame
# API, in builds with RMGUI_NATIVE_GPU=1 (the default; 0 or 1 only).
export RMGUI_NATIVE_GPU ?= 1
ifneq ($(RMGUI_NATIVE_GPU),0)
ifneq ($(RMGUI_NATIVE_GPU),1)
$(error RMGUI_NATIVE_GPU must be 0 or 1)
endif
endif
RMGUI_MODULES += gpu_resources
RMGUI_MOD_gpu_resources_SRCS = \
    rmgui/gpu/native/native_resources.c rmgui/gpu/native/native_atlas.c
RMGUI_MOD_gpu_resources_HEADERS =
RMGUI_MOD_gpu_resources_PRIVATE = rmgui/gpu/native/native_resources.h
RMGUI_MOD_gpu_resources_DEPS = base render
RMGUI_MODULES += gpu_native
RMGUI_MOD_gpu_native_HEADERS = rmgui/gpu/native/native_gpu.h
RMGUI_MOD_gpu_native_DEPS = base motion render gpu_resources
ifeq ($(RMGUI_NATIVE_GPU),1)
RMGUI_MOD_gpu_native_SRCS = \
    rmgui/gpu/native/native_gpu.c rmgui/gpu/native/native_registry.c \
    rmgui/gpu/native/native_frame.c rmgui/gpu/native/native_batch.c \
    rmgui/gpu/native/native_backend.c rmgui/gpu/native/native_text.c \
    rmgui/gpu/native/native_gradient.c rmgui/gpu/native/native_image.c \
    rmgui/gpu/native/native_sprites.c rmgui/gpu/native/native_geometry.c \
    rmgui/gpu/native/native_effects.c rmgui/gpu/native/native_blur.c \
    rmgui/gpu/native/native_layer.c
RMGUI_MOD_gpu_native_PRIVATE = \
    rmgui/gpu/native/native_internal.h rmgui/gpu/native/native_frame.h \
    rmgui/gpu/native/native_image.h rmgui/gpu/native/native_effects.h \
    rmgui/gpu/native/native_blur.h
else
RMGUI_MOD_gpu_native_SRCS =
RMGUI_MOD_gpu_native_PRIVATE =
endif

# Bounded GLB scenes and the CPU cel rasterizer.
RMGUI_MODULES += mesh
RMGUI_MOD_mesh_SRCS = \
    rmgui/mesh/mesh_load.c rmgui/mesh/mesh_scene.c rmgui/mesh/mesh_paint.c
RMGUI_MOD_mesh_HEADERS = \
    rmgui/mesh/mesh.h rmgui/mesh/mesh_paint.h \
    rmgui/mesh/mesh_large.h rmgui/mesh/mesh_large_paint.h
RMGUI_MOD_mesh_PRIVATE = rmgui/mesh/mesh_render.h
RMGUI_MOD_mesh_DEPS = base image

# Modules added after the original set.
include $(sort $(wildcard modules.d/*.mk))

# The selection a build compiles: every module unless RMGUI_SELECT names a
# subset, which must be closed under RMGUI_MOD_<m>_DEPS.
RMGUI_SELECT ?= $(RMGUI_MODULES)
RMGUI_UNKNOWN = $(filter-out $(RMGUI_MODULES),$(RMGUI_SELECT))
ifneq ($(RMGUI_UNKNOWN),)
$(error RMGUI_SELECT names unknown modules: $(RMGUI_UNKNOWN))
endif
RMGUI_OPEN = $(sort $(filter-out $(RMGUI_SELECT),$(foreach m,$(RMGUI_SELECT),$(RMGUI_MOD_$(m)_DEPS))))
ifneq ($(RMGUI_OPEN),)
$(error RMGUI_SELECT is not closed: add $(RMGUI_OPEN))
endif

RMGUI_SRCS = $(foreach m,$(RMGUI_SELECT),$(RMGUI_MOD_$(m)_SRCS))

# Installed flat as include/rmgui/<basename>.h whatever the source directory
# (basenames are unique); consumers include <rmgui/rmgui.h> or any single
# header of a selected module.
RMGUI_PUBLIC_HEADERS = rmgui/rmgui.h \
    $(foreach m,$(RMGUI_SELECT),$(RMGUI_MOD_$(m)_HEADERS))

# Implementation seams; never installed, never included by a consumer.
RMGUI_PRIVATE_HEADERS = $(foreach m,$(RMGUI_SELECT),$(RMGUI_MOD_$(m)_PRIVATE))

# The KDL reader the style codec links (rmgui/core/style_kdl.c). Its headers
# are a build input only: no public rmgui header exposes a ckdl type.
CKDL_SRCS = \
    vendor/ckdl/src/bigint.c vendor/ckdl/src/compat.c \
    vendor/ckdl/src/parser.c vendor/ckdl/src/str.c \
    vendor/ckdl/src/tokenizer.c vendor/ckdl/src/utf8.c

# One compiler contract for every target and every unit, library or test.
RMGUI_CFLAGS = -std=c11 -Wall -Wextra -Werror -pedantic -O2 -ffunction-sections -fdata-sections $(RMGUI_INCLUDE_FLAGS)
ifeq ($(RMGUI_OWNED_SOURCE_FAST_PATH),1)
RMGUI_CFLAGS += -DRMGUI_OWNED_SOURCE_FAST_PATH=1
endif
RMGUI_INCLUDE_DIRS = $(sort $(dir rmgui/rmgui.h $(foreach m,$(RMGUI_MODULES),$(RMGUI_MOD_$(m)_SRCS) $(RMGUI_MOD_$(m)_HEADERS) $(RMGUI_MOD_$(m)_PRIVATE))))
RMGUI_INCLUDE_FLAGS = $(addprefix -I,$(RMGUI_INCLUDE_DIRS))
RMGUI_CPPFLAGS = -isystem vendor/stb -isystem vendor/ckdl/include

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
