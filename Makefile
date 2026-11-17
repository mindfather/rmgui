# Makefile — the RMGui static library for six targets, and its checks.
#
#   make native         build/native/   with cc and ar
#   make wasm           build/wasm/     with emcc and emar; setjmp/longjmp
#                                       lowered through JS invoke_* stubs
#   make wasm-eh        build/wasm-eh/  with emcc and emar and
#                                       RMGUI_WASM_EH_CFLAGS: setjmp/longjmp
#                                       lowered to wasm exception handling,
#                                       for JSPI hosts
#   make windows-x86_64 build/windows-x86_64/  with x86_64-w64-mingw32-gcc
#                                       and x86_64-w64-mingw32-ar and
#                                       RMGUI_WINDOWS_CFLAGS (KDL_STATIC_LIB)
#   make macos-arm64    build/macos-arm64/  with aarch64-apple-darwin27-clang
#                                       and aarch64-apple-darwin27-ar
#                                       (osxcross), RMGUI_CFLAGS
#   make native-san     build/native-san/  with cc and ar and
#                                       RMGUI_SAN_CFLAGS (AddressSanitizer
#                                       and UBSan); consumers link with
#                                       RMGUI_SAN_LDFLAGS
#   make check-native   the native package, all through the consumer contract
#   make check-wasm     check-native, then the harness built with emcc from
#                       build/wasm and run under node, byte for byte against
#                       the native run
#   make check-wasm-eh  the same for build/wasm-eh
#   make check-native-san  the consumer built from build/native-san with
#                       RMGUI_SAN_CFLAGS and RMGUI_SAN_LDFLAGS, run with
#                       every AddressSanitizer and UBSan report fatal
#   make check-lib      all six archives, then the installed header set and
#                       the symbol namespace of native, wasm and wasm-eh
#   make showcase-native  build/native/rmgui-showcase: the showcase's CLI
#                       host, a script driver that prints receipts and
#                       writes sheets (the check-showcase oracle; it opens
#                       no window); its faces are linked in, so it runs
#                       from any directory
#   make showcase-windows  build/windows-x86_64/rmgui-showcase.exe: the
#                       same CLI host, statically linked against the
#                       windows-x86_64 archives
#   make showcase-x11   build/native/rmgui-showcase-window: the showcase in
#                       an X11 desktop window (links libX11, found with
#                       pkg-config x11)
#   make showcase-win32 build/windows-x86_64/rmgui-showcase-window.exe: the
#                       showcase in a Win32 desktop window, statically
#                       linked; it imports only system DLLs
#   make showcase-macos-arm64-window  build/macos-arm64/rmgui-showcase-window:
#                       the showcase in a Cocoa desktop window, linked
#                       against the macos-arm64 archives and the Cocoa
#                       framework
#   make showcase-web   build/showcase-web/: the showcase as a static page
#                       (index.html, rmgui.js, rmgui-showcase.js/.wasm,
#                       licenses/) linked from build/wasm-eh
#   make check-showcase the native showcase's receipts, live states, scripted
#                       interactions, quiet pointer moves, damaged frames
#                       (each checked against a whole repaint) and its coverage
#                       of build/native's whole public surface
#   make check-window   the X11 window host under Xvfb (/usr/bin/Xvfb,
#                       display :57): its pixels, input, idle CPU, resize and
#                       file dialogs against the CLI host; run locally, not
#                       in CI
#   make compile-commands  compile_commands.json for clangd: every source's
#                       native compile flags plus the staged
#                       build/native/include, which it stages first
#                       (convenience; the build never reads it)
#   make docs          README.md and the public headers' contract comments
#                       as HTML in build/docs/html/ (needs doxygen)
#
# Each target directory is a package: librmgui.a, libckdl.a,
# include/rmgui/*.h (public headers only), licenses/ (the notices of all code
# in the archives) and rmgui.target (label: version, ABI, toolchain, flags).
#
# The consumer contract: compile as C11 with -I<target>/include and the
# compile_flags rmgui.target names (windows-x86_64: RMGUI_WINDOWS_CFLAGS),
# include <rmgui/rmgui.h> or any single public header, and link
# `librmgui.a libckdl.a -lm` after the consumer's own objects, adding the
# consumer_link_flags rmgui.target names (wasm-eh: RMGUI_WASM_EH_LDFLAGS;
# native-san: RMGUI_SAN_LDFLAGS).
# Every test and the showcase are such consumers. GNU make; no other build
# tool.

include rmgui.mk

NATIVE_CC = cc
NATIVE_AR = ar
NATIVE_NM = nm
WASM_CC = emcc
WASM_AR = emar
WASM_NM = emnm
WINDOWS_CC = x86_64-w64-mingw32-gcc
WINDOWS_AR = x86_64-w64-mingw32-ar
MACOS_CC = aarch64-apple-darwin27-clang
MACOS_AR = aarch64-apple-darwin27-ar
NODE = node
# The library is bytes-in and ships no font; the painter checks need one.
# The default is the repository's own test face, never packaged: Noto Sans
# Regular, the static instance from Debian fonts-noto-core 20201225-2 with
# the outlines rmgui cannot reach emptied by tools/ttf-strip.py,
# Copyright 2022 The Noto Project Authors, SIL Open Font License 1.1
# (assets/fonts/OFL.txt).
RMGUI_TEST_FONT = assets/fonts/NotoSans-Regular.ttf

N = build/native
W = build/wasm
E = build/wasm-eh
X = build/windows-x86_64
M = build/macos-arm64
S = build/native-san

# The native-san profile: the same sources for cc with AddressSanitizer and
# UBSan instrumentation on every library and ckdl object. A codegen change,
# so it is a separate archive; its consumers compile with RMGUI_SAN_CFLAGS
# and must link with RMGUI_SAN_LDFLAGS, which pulls in both runtimes.
# -g1 (line tables, no full DWARF): the instrumented archive stays under
# the release asset cap while keeping line-level symbolization of
# library frames.
RMGUI_SAN_CFLAGS = -fsanitize=address,undefined,float-cast-overflow -fno-omit-frame-pointer -g1
RMGUI_SAN_LDFLAGS = -fsanitize=address,undefined,float-cast-overflow

# The windows-x86_64 profile: ckdl declares its API dllimport on _WIN32
# unless KDL_STATIC_LIB is defined (vendor/ckdl/include/kdl/common-macros.h),
# and libckdl.a is a static archive, so every library and ckdl object and
# every consumer compiles with it.
#
# -fdata-sections is dropped for this profile: GCC for mingw-w64 then emits
# every zero-initialised static into a `.data$name` section, so the PE image
# stores its zeros (a showcase with 60 MiB of static workspaces became a
# 69 MB exe, past the release publisher's 64 MiB inflated-archive cap). With
# the default placement they stay in .bss and cost no file space.
RMGUI_WINDOWS_CFLAGS = $(filter-out -fdata-sections,$(RMGUI_CFLAGS)) -DKDL_STATIC_LIB

PACKAGE_INPUTS = rmgui/rmgui.h LICENSE vendor/ckdl/COPYING \
                 vendor/stb/stb_truetype.h vendor/stb/stb_image.h \
                 assets/unicode/UNICODE-LICENSE.txt \
                 tools/stage-meta.sh rmgui.mk

N_LIB_OBJS = $(RMGUI_SRCS:%.c=$(N)/obj/%.o)
N_CKDL_OBJS = $(CKDL_SRCS:%.c=$(N)/obj/%.o)
N_HEADERS = $(addprefix $(N)/include/rmgui/,$(notdir $(RMGUI_PUBLIC_HEADERS)))
N_LINK = $(N)/librmgui.a $(N)/libckdl.a $(RMGUI_LDLIBS)

W_LIB_OBJS = $(RMGUI_SRCS:%.c=$(W)/obj/%.o)
W_CKDL_OBJS = $(CKDL_SRCS:%.c=$(W)/obj/%.o)
W_HEADERS = $(addprefix $(W)/include/rmgui/,$(notdir $(RMGUI_PUBLIC_HEADERS)))
W_LINK = $(W)/librmgui.a $(W)/libckdl.a $(RMGUI_LDLIBS)

E_LIB_OBJS = $(RMGUI_SRCS:%.c=$(E)/obj/%.o)
E_CKDL_OBJS = $(CKDL_SRCS:%.c=$(E)/obj/%.o)
E_HEADERS = $(addprefix $(E)/include/rmgui/,$(notdir $(RMGUI_PUBLIC_HEADERS)))
E_LINK = $(E)/librmgui.a $(E)/libckdl.a $(RMGUI_LDLIBS)

X_LIB_OBJS = $(RMGUI_SRCS:%.c=$(X)/obj/%.o)
X_CKDL_OBJS = $(CKDL_SRCS:%.c=$(X)/obj/%.o)
X_HEADERS = $(addprefix $(X)/include/rmgui/,$(notdir $(RMGUI_PUBLIC_HEADERS)))
X_LINK = $(X)/librmgui.a $(X)/libckdl.a $(RMGUI_LDLIBS)

M_LIB_OBJS = $(RMGUI_SRCS:%.c=$(M)/obj/%.o)
M_CKDL_OBJS = $(CKDL_SRCS:%.c=$(M)/obj/%.o)
M_HEADERS = $(addprefix $(M)/include/rmgui/,$(notdir $(RMGUI_PUBLIC_HEADERS)))
M_LINK = $(M)/librmgui.a $(M)/libckdl.a $(RMGUI_LDLIBS)

S_LIB_OBJS = $(RMGUI_SRCS:%.c=$(S)/obj/%.o)
S_CKDL_OBJS = $(CKDL_SRCS:%.c=$(S)/obj/%.o)
S_HEADERS = $(addprefix $(S)/include/rmgui/,$(notdir $(RMGUI_PUBLIC_HEADERS)))
S_LINK = $(S)/librmgui.a $(S)/libckdl.a $(RMGUI_LDLIBS)

# NODERAWFS: the wasm harness reads the font and fixture and writes its sheet
# on the host filesystem, so parity compares the same bytes, not a loader.
# STACK_SIZE: the consumer drivers' own frames (schema-2 round-trip text
# buffers, snapshot copies) inlined past wasm's 64 KiB default at -O2; the
# library's frames stay within the 64 KiB budget test-kernel asserts.
WASM_TEST_LDFLAGS = -sENVIRONMENT=node -sNODERAWFS=1 -sALLOW_MEMORY_GROWTH=1 \
    -sSTACK_SIZE=262144

CONFORMANCE_SRCS = \
    tests/conformance/main.c tests/conformance/fixture.c \
    tests/conformance/declared.c tests/conformance/sheet.c \
    tests/conformance/checks_basic.c tests/conformance/checks_frame.c \
    tests/conformance/vocabulary.c tests/conformance/completeness.c
CONFORMANCE_FIXTURE = tests/fixtures/wysiwym-conformance/style.kdl
N_CONFORMANCE_OBJS = $(CONFORMANCE_SRCS:%.c=$(N)/%.o)
W_CONFORMANCE_OBJS = $(CONFORMANCE_SRCS:%.c=$(W)/%.o)
E_CONFORMANCE_OBJS = $(CONFORMANCE_SRCS:%.c=$(E)/%.o)

# The showcase (showcase/) is a consumer like the tests: it compiles against
# <target>/include and links the built archives. Its faces are the variant
# files the FONTS table in showcase/rmgui_showcase.c names, and this list must
# name exactly those: tools/bin2c.c turns them into one generated source,
# $(SHOWCASE_FACES_SRC), whose object every showcase target links, so each
# host hands rmgui_font_init read-only bytes from its own static data and
# reads no font file at run time. The faces are stripped by
# tools/ttf-strip.py (outlines kept only for rmgui's repertoire).
SHOWCASE_FACES = \
    assets/fonts/NotoSans-Regular.ttf assets/fonts/NotoSans-Bold.ttf \
    assets/fonts/NotoSans-Italic.ttf assets/fonts/NotoSerif-Regular.ttf \
    assets/fonts/NotoSerif-Italic.ttf assets/fonts/NotoSansMono-Regular.ttf \
    assets/fonts/NotoSansMono-Bold.ttf
SHOWCASE_GLBS = assets/tycoon/start.glb assets/tycoon/volume.glb \
    assets/tycoon/bell.glb assets/tycoon/bug.glb assets/tycoon/gear.glb
SHOWCASE_IMAGES = tests/fixtures/image_jpeg_showcase.png \
    tests/fixtures/image_jpeg_baseline.jpg \
    tests/fixtures/image_jpeg_progressive.jpg \
    tests/fixtures/image_jpeg_showcase_lossy.webp \
    tests/fixtures/image_jpeg_showcase_lossless.webp
SHOWCASE_SRCS = \
    showcase/rmgui_showcase.c showcase/rmgui_showcase_exhibit.c \
    showcase/rmgui_showcase_report.c \
    showcase/rmgui_showcase_vars.c showcase/rmgui_showcase_pages.c \
    showcase/rmgui_showcase_topics.c \
    showcase/rmgui_showcase_page_gradients.c \
    showcase/rmgui_showcase_page_strokes.c \
    showcase/rmgui_showcase_page_skinfill.c \
    showcase/rmgui_showcase_classes.c showcase/rmgui_showcase_inspector.c \
    showcase/rmgui_showcase_settings.c showcase/rmgui_showcase_kernel.c \
    showcase/rmgui_showcase_desktop.c showcase/rmgui_showcase_page_draw.c \
    showcase/rmgui_showcase_page_text.c showcase/rmgui_showcase_page_layout.c \
    showcase/rmgui_showcase_page_input.c \
    showcase/rmgui_showcase_page_scroll.c \
    showcase/rmgui_showcase_page_overlay.c \
    showcase/rmgui_showcase_page_about.c showcase/rmgui_showcase_page_document.c \
    showcase/rmgui_showcase_page_motion.c showcase/rmgui_showcase_page_effects.c \
    showcase/rmgui_showcase_page_tracks.c \
    showcase/rmgui_showcase_page_backdrops.c showcase/rmgui_showcase_page_target.c \
    showcase/rmgui_showcase_page_charts.c \
    showcase/rmgui_showcase_page_progress.c showcase/rmgui_showcase_page_skins.c \
    showcase/rmgui_showcase_skins.c showcase/rmgui_showcase_desktop_art.c \
    showcase/rmgui_showcase_chrome.c showcase/rmgui_showcase_desktop_tiger.c \
    showcase/rmgui_showcase_desktop_vista.c \
    showcase/rmgui_showcase_skin_bevel_classic.c \
    showcase/rmgui_showcase_skin_pixel_retro.c \
    showcase/rmgui_showcase_page_docking.c \
    showcase/rmgui_showcase_page_shapes.c showcase/rmgui_showcase_page_patterns.c \
    showcase/rmgui_showcase_page_images.c showcase/rmgui_showcase_assets.c \
    showcase/rmgui_showcase_page_image_formats.c \
    showcase/rmgui_showcase_page_layout_storage.c showcase/rmgui_showcase_page_paths.c \
    showcase/rmgui_showcase_page_style_config.c \
    showcase/rmgui_showcase_page_a11y.c \
    showcase/rmgui_showcase_page_taskbar.c \
    showcase/rmgui_showcase_page_widgets.c \
    showcase/rmgui_showcase_page_shaping.c \
    showcase/rmgui_showcase_page_models.c \
    showcase/rmgui_showcase_page_controls.c \
    showcase/rmgui_showcase_page_examples.c \
    showcase/rmgui_showcase_page_recipes.c \
    showcase/rmgui_showcase_docking_content.c \
    showcase/rmgui_showcase_specimens.c \
    showcase/rmgui_showcase_paint.c showcase/rmgui_showcase_anim.c \
    showcase/rmgui_showcase_input.c showcase/rmgui_showcase_receipts.c
# Every showcase frame stays small: page state lives in `g`, never on the
# stack, which is what keeps the wasm host inside SHOWCASE_WEB_LDFLAGS's
# STACK_SIZE.
SHOWCASE_CFLAGS = -Wframe-larger-than=4096
SHOWCASE_CPPFLAGS = -Irmgui/core
SHOWCASE_CLI_SRCS = $(SHOWCASE_SRCS) showcase/rmgui_host_cli.c
GEN = build/gen
SHOWCASE_FACES_SRC = $(GEN)/showcase_faces.c
N_SHOWCASE_OBJS = $(SHOWCASE_CLI_SRCS:%.c=$(N)/%.o) $(N)/showcase/faces.o
E_SHOWCASE_OBJS = $(SHOWCASE_SRCS:%.c=$(E)/%.o) $(E)/showcase/faces.o
SHOWCASE_WEB = build/showcase-web
# Both browser renderers expose the complete showcase host contract. Derive
# exports from declarations so an additive showcase API cannot silently vanish
# from either browser module.
SHOWCASE_EXPORTS = $(shell awk 'BEGIN { printf "_malloc,_free" } /^[[:alpha:]_].*rmgui_showcase_[[:alnum:]_]*/ { match($$0, /rmgui_showcase_[[:alnum:]_]*/); printf ",_%s", substr($$0, RSTART, RLENGTH) }' showcase/rmgui_showcase.h)
# HEAPU8 presents the framebuffer; UTF8ToString reads the C receipt lines;
# lengthBytesUTF8/stringToUTF8 write a string into the module's memory.
SHOWCASE_RUNTIME_METHODS = HEAPU8,UTF8ToString,lengthBytesUTF8,stringToUTF8
ifeq ($(SHOWCASE_TEST_EDGES),1)
SHOWCASE_TEST_OBJS = $(E)/tests/gpu_showcase_mesh.o
SHOWCASE_TEST_EXPORTS = ,_rmgui_test_mesh_edges
endif
# The sheet bound is 8192x4608 device px. The RGBA framebuffer, the backdrop
# scene cache and the animation scratch (kept while the sheet's size and page
# hold; released before a resize reallocates the framebuffer) can each
# occupy 144 MiB. The sprite arena is capped at 96 MiB, with the previous
# arena retained during a resize allocation; leave headroom for all five,
# page state and allocator overhead.
# STACK_SIZE: the library's 64 KiB frame budget (test-kernel) plus as much
# again for the showcase's own frames, each under SHOWCASE_CFLAGS' 4 KiB.
# wasm has no stack guard at -O2: an overflow writes into static data.
# The CPU starts with 80 MiB (the showcase's static pages need 75 MB); the GPU's
# additional bounded record arenas need 104 MiB. Framebuffer and cache
# allocations grow within the same 768 MiB cap.
SHOWCASE_WEB_LDFLAGS = --no-entry -sMODULARIZE=1 \
    -sEXPORT_NAME=createRmguiShowcase -sENVIRONMENT=web -sINVOKE_RUN=0 \
    -sNO_EXIT_RUNTIME=1 -sALLOW_MEMORY_GROWTH=1 -sMAXIMUM_MEMORY=768MB \
    -sINITIAL_MEMORY=80MB -sSTACK_SIZE=131072 \
    -sEXPORTED_FUNCTIONS=$(SHOWCASE_EXPORTS)$(SHOWCASE_TEST_EXPORTS) \
    -sEXPORTED_RUNTIME_METHODS=$(SHOWCASE_RUNTIME_METHODS)

all: native

native: $(N)/librmgui.a $(N)/libckdl.a $(N_HEADERS) $(N)/rmgui.target

wasm: $(W)/librmgui.a $(W)/libckdl.a $(W_HEADERS) $(W)/rmgui.target

wasm-eh: $(E)/librmgui.a $(E)/libckdl.a $(E_HEADERS) $(E)/rmgui.target

windows-x86_64: $(X)/librmgui.a $(X)/libckdl.a $(X_HEADERS) $(X)/rmgui.target

macos-arm64: $(M)/librmgui.a $(M)/libckdl.a $(M_HEADERS) $(M)/rmgui.target

native-san: $(S)/librmgui.a $(S)/libckdl.a $(S_HEADERS) $(S)/rmgui.target

# ------------------------------------------------------------- library

$(N)/obj/%.o: %.c rmgui.mk
	@mkdir -p $(@D)
	$(NATIVE_CC) $(RMGUI_CFLAGS) $(RMGUI_CPPFLAGS) -MMD -MP -c $< -o $@

$(W)/obj/%.o: %.c rmgui.mk
	@mkdir -p $(@D)
	$(WASM_CC) $(RMGUI_CFLAGS) $(RMGUI_CPPFLAGS) -MMD -MP -c $< -o $@

$(E)/obj/%.o: %.c rmgui.mk
	@mkdir -p $(@D)
	$(WASM_CC) $(RMGUI_CFLAGS) $(RMGUI_WASM_EH_CFLAGS) $(RMGUI_CPPFLAGS) \
	    -MMD -MP -c $< -o $@

$(X)/obj/%.o: %.c rmgui.mk
	@mkdir -p $(@D)
	$(WINDOWS_CC) $(RMGUI_WINDOWS_CFLAGS) $(RMGUI_CPPFLAGS) -MMD -MP -c $< -o $@

$(M)/obj/%.o: %.c rmgui.mk
	@mkdir -p $(@D)
	$(MACOS_CC) $(RMGUI_CFLAGS) $(RMGUI_CPPFLAGS) -MMD -MP -c $< -o $@

$(S)/obj/%.o: %.c rmgui.mk
	@mkdir -p $(@D)
	$(NATIVE_CC) $(RMGUI_CFLAGS) $(RMGUI_SAN_CFLAGS) $(RMGUI_CPPFLAGS) \
	    -MMD -MP -c $< -o $@

$(N)/librmgui.a: $(N_LIB_OBJS)
	rm -f $@
	$(NATIVE_AR) rcs $@ $(N_LIB_OBJS)

$(N)/libckdl.a: $(N_CKDL_OBJS)
	rm -f $@
	$(NATIVE_AR) rcs $@ $(N_CKDL_OBJS)

$(W)/librmgui.a: $(W_LIB_OBJS)
	rm -f $@
	$(WASM_AR) rcs $@ $(W_LIB_OBJS)

$(W)/libckdl.a: $(W_CKDL_OBJS)
	rm -f $@
	$(WASM_AR) rcs $@ $(W_CKDL_OBJS)

$(E)/librmgui.a: $(E_LIB_OBJS)
	rm -f $@
	$(WASM_AR) rcs $@ $(E_LIB_OBJS)

$(E)/libckdl.a: $(E_CKDL_OBJS)
	rm -f $@
	$(WASM_AR) rcs $@ $(E_CKDL_OBJS)

$(X)/librmgui.a: $(X_LIB_OBJS)
	rm -f $@
	$(WINDOWS_AR) rcs $@ $(X_LIB_OBJS)

$(X)/libckdl.a: $(X_CKDL_OBJS)
	rm -f $@
	$(WINDOWS_AR) rcs $@ $(X_CKDL_OBJS)

$(M)/librmgui.a: $(M_LIB_OBJS)
	rm -f $@
	$(MACOS_AR) rcs $@ $(M_LIB_OBJS)

$(M)/libckdl.a: $(M_CKDL_OBJS)
	rm -f $@
	$(MACOS_AR) rcs $@ $(M_CKDL_OBJS)

$(S)/librmgui.a: $(S_LIB_OBJS)
	rm -f $@
	$(NATIVE_AR) rcs $@ $(S_LIB_OBJS)

$(S)/libckdl.a: $(S_CKDL_OBJS)
	rm -f $@
	$(NATIVE_AR) rcs $@ $(S_CKDL_OBJS)

$(N)/include/rmgui/%.h: rmgui/%.h
	@mkdir -p $(@D)
	cp $< $@

$(N)/include/rmgui/%.h: rmgui/core/%.h
	@mkdir -p $(@D)
	cp $< $@

$(N)/include/rmgui/%.h: rmgui/elements/%.h
	@mkdir -p $(@D)
	cp $< $@

$(N)/include/rmgui/%.h: rmgui/effects/%.h
	@mkdir -p $(@D)
	cp $< $@

$(W)/include/rmgui/%.h: rmgui/%.h
	@mkdir -p $(@D)
	cp $< $@

$(W)/include/rmgui/%.h: rmgui/core/%.h
	@mkdir -p $(@D)
	cp $< $@

$(W)/include/rmgui/%.h: rmgui/elements/%.h
	@mkdir -p $(@D)
	cp $< $@

$(W)/include/rmgui/%.h: rmgui/effects/%.h
	@mkdir -p $(@D)
	cp $< $@

$(E)/include/rmgui/%.h: rmgui/%.h
	@mkdir -p $(@D)
	cp $< $@

$(E)/include/rmgui/%.h: rmgui/core/%.h
	@mkdir -p $(@D)
	cp $< $@

$(E)/include/rmgui/%.h: rmgui/elements/%.h
	@mkdir -p $(@D)
	cp $< $@

$(E)/include/rmgui/%.h: rmgui/effects/%.h
	@mkdir -p $(@D)
	cp $< $@

$(X)/include/rmgui/%.h: rmgui/%.h
	@mkdir -p $(@D)
	cp $< $@

$(X)/include/rmgui/%.h: rmgui/core/%.h
	@mkdir -p $(@D)
	cp $< $@

$(X)/include/rmgui/%.h: rmgui/elements/%.h
	@mkdir -p $(@D)
	cp $< $@

$(X)/include/rmgui/%.h: rmgui/effects/%.h
	@mkdir -p $(@D)
	cp $< $@

$(M)/include/rmgui/%.h: rmgui/%.h
	@mkdir -p $(@D)
	cp $< $@

$(M)/include/rmgui/%.h: rmgui/core/%.h
	@mkdir -p $(@D)
	cp $< $@

$(M)/include/rmgui/%.h: rmgui/elements/%.h
	@mkdir -p $(@D)
	cp $< $@

$(M)/include/rmgui/%.h: rmgui/effects/%.h
	@mkdir -p $(@D)
	cp $< $@

$(S)/include/rmgui/%.h: rmgui/%.h
	@mkdir -p $(@D)
	cp $< $@

$(S)/include/rmgui/%.h: rmgui/core/%.h
	@mkdir -p $(@D)
	cp $< $@

$(S)/include/rmgui/%.h: rmgui/elements/%.h
	@mkdir -p $(@D)
	cp $< $@

$(S)/include/rmgui/%.h: rmgui/effects/%.h
	@mkdir -p $(@D)
	cp $< $@

$(N)/include/rmgui/%.h: rmgui/mesh/%.h
	@mkdir -p $(@D)
	cp $< $@

$(W)/include/rmgui/%.h: rmgui/mesh/%.h
	@mkdir -p $(@D)
	cp $< $@

$(E)/include/rmgui/%.h: rmgui/mesh/%.h
	@mkdir -p $(@D)
	cp $< $@

$(X)/include/rmgui/%.h: rmgui/mesh/%.h
	@mkdir -p $(@D)
	cp $< $@

$(M)/include/rmgui/%.h: rmgui/mesh/%.h
	@mkdir -p $(@D)
	cp $< $@

$(S)/include/rmgui/%.h: rmgui/mesh/%.h
	@mkdir -p $(@D)
	cp $< $@

$(N)/include/rmgui/%.h: rmgui/gpu/%.h
	@mkdir -p $(@D)
	cp $< $@

$(W)/include/rmgui/%.h: rmgui/gpu/%.h
	@mkdir -p $(@D)
	cp $< $@

$(E)/include/rmgui/%.h: rmgui/gpu/%.h
	@mkdir -p $(@D)
	cp $< $@

$(X)/include/rmgui/%.h: rmgui/gpu/%.h
	@mkdir -p $(@D)
	cp $< $@

$(M)/include/rmgui/%.h: rmgui/gpu/%.h
	@mkdir -p $(@D)
	cp $< $@

$(S)/include/rmgui/%.h: rmgui/gpu/%.h
	@mkdir -p $(@D)
	cp $< $@

$(N)/include/rmgui/%.h: rmgui/codecs/%.h
	@mkdir -p $(@D)
	cp $< $@

$(W)/include/rmgui/%.h: rmgui/codecs/%.h
	@mkdir -p $(@D)
	cp $< $@

$(E)/include/rmgui/%.h: rmgui/codecs/%.h
	@mkdir -p $(@D)
	cp $< $@

$(X)/include/rmgui/%.h: rmgui/codecs/%.h
	@mkdir -p $(@D)
	cp $< $@

$(M)/include/rmgui/%.h: rmgui/codecs/%.h
	@mkdir -p $(@D)
	cp $< $@

$(S)/include/rmgui/%.h: rmgui/codecs/%.h
	@mkdir -p $(@D)
	cp $< $@

$(N)/include/rmgui/%.h: rmgui/paths/%.h
	@mkdir -p $(@D)
	cp $< $@

$(W)/include/rmgui/%.h: rmgui/paths/%.h
	@mkdir -p $(@D)
	cp $< $@

$(E)/include/rmgui/%.h: rmgui/paths/%.h
	@mkdir -p $(@D)
	cp $< $@

$(X)/include/rmgui/%.h: rmgui/paths/%.h
	@mkdir -p $(@D)
	cp $< $@

$(M)/include/rmgui/%.h: rmgui/paths/%.h
	@mkdir -p $(@D)
	cp $< $@

$(S)/include/rmgui/%.h: rmgui/paths/%.h
	@mkdir -p $(@D)
	cp $< $@

$(N)/rmgui.target: $(PACKAGE_INPUTS)
	sh tools/stage-meta.sh $(N) native '$(NATIVE_CC)' '$(RMGUI_CFLAGS)'

$(W)/rmgui.target: $(PACKAGE_INPUTS)
	sh tools/stage-meta.sh $(W) wasm '$(WASM_CC)' '$(RMGUI_CFLAGS)'

$(E)/rmgui.target: $(PACKAGE_INPUTS)
	sh tools/stage-meta.sh $(E) wasm-eh '$(WASM_CC)' \
	    '$(RMGUI_CFLAGS) $(RMGUI_WASM_EH_CFLAGS)' '$(RMGUI_WASM_EH_LDFLAGS)'

$(X)/rmgui.target: $(PACKAGE_INPUTS)
	sh tools/stage-meta.sh $(X) windows-x86_64 '$(WINDOWS_CC)' \
	    '$(RMGUI_WINDOWS_CFLAGS)'

$(M)/rmgui.target: $(PACKAGE_INPUTS)
	sh tools/stage-meta.sh $(M) macos-arm64 '$(MACOS_CC)' '$(RMGUI_CFLAGS)'

$(S)/rmgui.target: $(PACKAGE_INPUTS)
	sh tools/stage-meta.sh $(S) native-san '$(NATIVE_CC)' \
	    '$(RMGUI_CFLAGS) $(RMGUI_SAN_CFLAGS)' '$(RMGUI_SAN_LDFLAGS)'

# --------------------------------------------------------------- tests

$(N)/tests/%.o: tests/%.c $(N_HEADERS)
	@mkdir -p $(@D)
	$(NATIVE_CC) $(RMGUI_CFLAGS) -I$(N)/include -MMD -MP -c $< -o $@

$(W)/tests/%.o: tests/%.c $(W_HEADERS)
	@mkdir -p $(@D)
	$(WASM_CC) $(RMGUI_CFLAGS) -I$(W)/include -MMD -MP -c $< -o $@

$(E)/tests/%.o: tests/%.c $(E_HEADERS)
	@mkdir -p $(@D)
	$(WASM_CC) $(RMGUI_CFLAGS) $(RMGUI_WASM_EH_CFLAGS) -I$(E)/include \
	    -MMD -MP -c $< -o $@

# The sanitizer flags live in this file, so a flag change rebuilds the
# consumer rather than leaving it uninstrumented.
$(S)/tests/%.o: tests/%.c $(S_HEADERS) Makefile
	@mkdir -p $(@D)
	$(NATIVE_CC) $(RMGUI_CFLAGS) $(RMGUI_SAN_CFLAGS) -I$(S)/include \
	    -MMD -MP -c $< -o $@

# The second stb_truetype provider: the consumer compiles its own copy of the
# vendored header's implementation beside the library's private one.
$(N)/tests/stb_provider.o: tests/stb_provider.c $(N_HEADERS)
	@mkdir -p $(@D)
	$(NATIVE_CC) $(RMGUI_CFLAGS) -I$(N)/include -isystem vendor/stb \
	    -MMD -MP -c $< -o $@

$(W)/tests/stb_provider.o: tests/stb_provider.c $(W_HEADERS)
	@mkdir -p $(@D)
	$(WASM_CC) $(RMGUI_CFLAGS) -I$(W)/include -isystem vendor/stb \
	    -MMD -MP -c $< -o $@

$(E)/tests/stb_provider.o: tests/stb_provider.c $(E_HEADERS)
	@mkdir -p $(@D)
	$(WASM_CC) $(RMGUI_CFLAGS) $(RMGUI_WASM_EH_CFLAGS) -I$(E)/include \
	    -isystem vendor/stb -MMD -MP -c $< -o $@

# The second stb_image provider, the same arrangement for the PNG decoder.
$(N)/tests/stb_image_provider.o: tests/stb_image_provider.c $(N_HEADERS)
	@mkdir -p $(@D)
	$(NATIVE_CC) $(RMGUI_CFLAGS) -I$(N)/include -isystem vendor/stb \
	    -MMD -MP -c $< -o $@

$(W)/tests/stb_image_provider.o: tests/stb_image_provider.c $(W_HEADERS)
	@mkdir -p $(@D)
	$(WASM_CC) $(RMGUI_CFLAGS) -I$(W)/include -isystem vendor/stb \
	    -MMD -MP -c $< -o $@

$(E)/tests/stb_image_provider.o: tests/stb_image_provider.c $(E_HEADERS)
	@mkdir -p $(@D)
	$(WASM_CC) $(RMGUI_CFLAGS) $(RMGUI_WASM_EH_CFLAGS) -I$(E)/include \
	    -isystem vendor/stb -MMD -MP -c $< -o $@

$(N)/test-consumer: $(N)/tests/consumer.o $(N)/librmgui.a $(N)/libckdl.a
	$(NATIVE_CC) -o $@ $(N)/tests/consumer.o $(N_LINK)

# Every archive member at once: no member may duplicate another's global or
# need a symbol neither archive defines.
$(N)/test-whole-archive: $(N)/tests/consumer.o $(N)/librmgui.a $(N)/libckdl.a
	$(NATIVE_CC) -o $@ $(N)/tests/consumer.o \
	    -Wl,--whole-archive $(N)/librmgui.a $(N)/libckdl.a \
	    -Wl,--no-whole-archive $(RMGUI_LDLIBS)

$(N)/test-kernel: $(N)/tests/kernel.o $(N)/librmgui.a $(N)/libckdl.a
	$(NATIVE_CC) -o $@ $(N)/tests/kernel.o $(N_LINK)

$(N)/test-faces: $(N)/tests/faces.o $(N)/librmgui.a $(N)/libckdl.a
	$(NATIVE_CC) -o $@ $(N)/tests/faces.o $(N_LINK)

$(N)/test-stb-provider: $(N)/tests/stb_provider.o $(N)/librmgui.a $(N)/libckdl.a
	$(NATIVE_CC) -o $@ $(N)/tests/stb_provider.o $(N_LINK)

$(N)/test-stb-image-provider: $(N)/tests/stb_image_provider.o $(N)/librmgui.a $(N)/libckdl.a
	$(NATIVE_CC) -o $@ $(N)/tests/stb_image_provider.o $(N_LINK)

# Fault injection compiles the private decoder with local substitutions;
# every other PNG test remains an installed-header consumer.
$(N)/tests/image_png_alloc.o: tests/image_png_alloc.c tests/image_png.c \
                            rmgui/core/image.c vendor/stb/stb_image.h $(N_HEADERS)
	@mkdir -p $(@D)
	$(NATIVE_CC) $(RMGUI_CFLAGS) -I$(N)/include -isystem vendor/stb \
	    -MMD -MP -c $< -o $@

$(N)/test-image_png_alloc: $(N)/tests/image_png_alloc.o $(N)/librmgui.a $(N)/libckdl.a
	$(NATIVE_CC) -o $@ $< $(N_LINK)

$(N)/tests/text_flow.o $(S)/tests/text_flow.o: private RMGUI_CFLAGS += -isystem vendor/stb

$(N)/test-text_flow: $(N)/tests/text_flow.o $(N)/librmgui.a $(N)/libckdl.a
	$(NATIVE_CC) -Wl,--wrap=rmgui_text_flow_line_prefix,--wrap=rmgui__font_face_kern,--wrap=rmgui__font_face_token,--wrap=rmgui__font_face_advance \
	    -o $@ $< $(N_LINK)

$(S)/test-text_flow: $(S)/tests/text_flow.o $(S)/librmgui.a $(S)/libckdl.a
	$(NATIVE_CC) $(RMGUI_SAN_LDFLAGS) \
	    -Wl,--wrap=rmgui_text_flow_line_prefix,--wrap=rmgui__font_face_kern,--wrap=rmgui__font_face_token,--wrap=rmgui__font_face_advance \
	    -o $@ $< $(S_LINK)


check-native: $(N)/test-text_flow

check-native-san: $(S)/test-text_flow

$(N)/test-conformance: $(N_CONFORMANCE_OBJS) $(N)/librmgui.a $(N)/libckdl.a
	$(NATIVE_CC) -o $@ $(N_CONFORMANCE_OBJS) $(N_LINK)

# The pixel-contract tests. Each prints its contract result, and with
# --digest one line hashing a fixed scene; every target's line must equal the
# native one. FX_ARGS_<test> is the test's trailing argument list.
# Modules added after the original set register their tests in
# modules.d/tests/<module>.mk (FX_TESTS +=, FX_ARGS_<test>, per-test flags).
-include $(sort $(wildcard modules.d/tests/*.mk))
FX_TESTS += motion element_motion motion_store layer particle backdrop field_glyphs
FX_ARGS_layer = $(RMGUI_TEST_FONT)
FX_ARGS_field_glyphs = $(RMGUI_TEST_FONT)
FX_TESTS += draw_aa draw_aa_spans
FX_TESTS += fb_blit
FX_TESTS += mask
FX_TESTS += gradient rounded image_fill
FX_TESTS += shape_paint
FX_TESTS += chart_series
FX_TESTS += chart_axis
FX_ARGS_chart_axis = $(RMGUI_TEST_FONT)
FX_TESTS += chart_perf
FX_ARGS_chart_perf = $(RMGUI_TEST_FONT)
FX_TESTS += target_effects target_record_layer target_record_total target_record_package target_clip
FX_TESTS += target_mutations
FX_ARGS_target_mutations = $(RMGUI_TEST_FONT)
FX_TESTS += target_stream_image
$(N)/tests/target_mutations.o $(W)/tests/target_mutations.o \
$(E)/tests/target_mutations.o $(S)/tests/target_mutations.o: \
    private RMGUI_CFLAGS += -Irmgui/core -Irmgui/gpu
FX_TESTS += chart_candles
FX_TESTS += chart_plot
FX_ARGS_chart_plot = $(RMGUI_TEST_FONT)
FX_TESTS += dock
FX_TESTS += pattern
FX_TESTS += emboss
FX_TESTS += image_png
FX_TESTS += input_shape image_button image_paint
FX_TESTS += style_assets style_palette progress window_frame_parts scroll_parts skin section
FX_TESTS += skin_builtin
FX_TESTS += corner_radius
$(N)/test-skin_builtin $(W)/test-skin_builtin.js \
$(E)/test-skin_builtin.js $(S)/test-skin_builtin: private FX_LDFLAGS = \
    -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free
FX_TESTS += mesh
$(N)/tests/mesh.o $(W)/tests/mesh.o $(E)/tests/mesh.o $(S)/tests/mesh.o: tests/mesh_large_cases.h
FX_ARGS_progress = $(RMGUI_TEST_FONT)
FX_ARGS_window_frame_parts = $(RMGUI_TEST_FONT)
FX_ARGS_section = $(RMGUI_TEST_FONT)
FX_ARGS_skin = $(RMGUI_TEST_FONT)
FX_TESTS += skin_fidelity
FX_ARGS_skin_fidelity = $(RMGUI_TEST_FONT)
FX_TESTS += font_emoji
FX_ARGS_font_emoji = assets/fonts/NotoSansMono-Regular.ttf
FX_TESTS += font_image
FX_ARGS_font_image = $(RMGUI_TEST_FONT)
$(N)/tests/font_emoji.o $(W)/tests/font_emoji.o \
$(E)/tests/font_emoji.o $(S)/tests/font_emoji.o: private RMGUI_CFLAGS += -isystem vendor/stb

$(FX_TESTS:%=$(N)/test-%): $(N)/test-%: $(N)/tests/%.o $(N)/librmgui.a \
                                        $(N)/libckdl.a Makefile
	$(NATIVE_CC) $(FX_LDFLAGS) -o $@ $< $(N_LINK)

$(W)/test-consumer.js: $(W)/tests/consumer.o $(W)/librmgui.a $(W)/libckdl.a Makefile
	$(WASM_CC) -O2 $(WASM_TEST_LDFLAGS) -o $@ $(W)/tests/consumer.o $(W_LINK)

$(W)/test-stb-provider.js: $(W)/tests/stb_provider.o $(W)/librmgui.a $(W)/libckdl.a Makefile
	$(WASM_CC) -O2 $(WASM_TEST_LDFLAGS) -o $@ $(W)/tests/stb_provider.o $(W_LINK)

$(W)/test-stb-image-provider.js: $(W)/tests/stb_image_provider.o $(W)/librmgui.a $(W)/libckdl.a Makefile
	$(WASM_CC) -O2 $(WASM_TEST_LDFLAGS) -o $@ $(W)/tests/stb_image_provider.o $(W_LINK)

$(W)/test-conformance.js: $(W_CONFORMANCE_OBJS) $(W)/librmgui.a $(W)/libckdl.a Makefile
	$(WASM_CC) -O2 $(WASM_TEST_LDFLAGS) -o $@ $(W_CONFORMANCE_OBJS) $(W_LINK)

$(FX_TESTS:%=$(W)/test-%.js): $(W)/test-%.js: $(W)/tests/%.o $(W)/librmgui.a \
                                              $(W)/libckdl.a Makefile
	$(WASM_CC) -O2 $(WASM_TEST_LDFLAGS) $(FX_LDFLAGS) -o $@ $< $(W_LINK)

$(E)/test-consumer.js: $(E)/tests/consumer.o $(E)/librmgui.a $(E)/libckdl.a Makefile
	$(WASM_CC) -O2 $(RMGUI_WASM_EH_LDFLAGS) $(WASM_TEST_LDFLAGS) -o $@ \
	    $(E)/tests/consumer.o $(E_LINK)

$(E)/test-stb-provider.js: $(E)/tests/stb_provider.o $(E)/librmgui.a $(E)/libckdl.a Makefile
	$(WASM_CC) -O2 $(RMGUI_WASM_EH_LDFLAGS) $(WASM_TEST_LDFLAGS) -o $@ \
	    $(E)/tests/stb_provider.o $(E_LINK)

$(E)/test-stb-image-provider.js: $(E)/tests/stb_image_provider.o $(E)/librmgui.a $(E)/libckdl.a Makefile
	$(WASM_CC) -O2 $(RMGUI_WASM_EH_LDFLAGS) $(WASM_TEST_LDFLAGS) -o $@ \
	    $(E)/tests/stb_image_provider.o $(E_LINK)

$(E)/test-conformance.js: $(E_CONFORMANCE_OBJS) $(E)/librmgui.a $(E)/libckdl.a Makefile
	$(WASM_CC) -O2 $(RMGUI_WASM_EH_LDFLAGS) $(WASM_TEST_LDFLAGS) -o $@ \
	    $(E_CONFORMANCE_OBJS) $(E_LINK)

$(FX_TESTS:%=$(E)/test-%.js): $(E)/test-%.js: $(E)/tests/%.o $(E)/librmgui.a \
                                              $(E)/libckdl.a Makefile
	$(WASM_CC) -O2 $(RMGUI_WASM_EH_LDFLAGS) $(WASM_TEST_LDFLAGS) \
	    $(FX_LDFLAGS) -o $@ $< $(E_LINK)

$(S)/test-consumer: $(S)/tests/consumer.o $(S)/librmgui.a $(S)/libckdl.a Makefile
	$(NATIVE_CC) $(RMGUI_SAN_LDFLAGS) -o $@ $(S)/tests/consumer.o $(S_LINK)

$(FX_TESTS:%=$(S)/test-%): $(S)/test-%: $(S)/tests/%.o $(S)/librmgui.a \
                                        $(S)/libckdl.a Makefile
	$(NATIVE_CC) $(RMGUI_SAN_LDFLAGS) $(FX_LDFLAGS) -o $@ $< $(S_LINK)

RECORD_WRAP = -Wl,--wrap=malloc -Wl,--wrap=calloc -Wl,--wrap=realloc
RECORD_DRIVERS = core painters
RECORD_FX_TESTS = target_effects target_record_layer target_record_total target_record_package target_clip target_mutations target_stream_image
$(RECORD_DRIVERS:%=$(N)/test-target_record_%): $(N)/test-target_record_%: \
        tests/target_record_%.c $(N_HEADERS) $(N)/librmgui.a $(N)/libckdl.a
	$(NATIVE_CC) $(RMGUI_CFLAGS) -I$(N)/include -I$(N)/include/rmgui \
	    $< $(RECORD_WRAP) $(N_LINK) -o $@
$(RECORD_DRIVERS:%=$(S)/test-target_record_%): $(S)/test-target_record_%: \
        tests/target_record_%.c $(S_HEADERS) $(S)/librmgui.a $(S)/libckdl.a
	$(NATIVE_CC) $(RMGUI_CFLAGS) $(RMGUI_SAN_CFLAGS) \
	    -I$(S)/include -I$(S)/include/rmgui $< $(RECORD_WRAP) \
	    $(S_LINK) $(RMGUI_SAN_LDFLAGS) -o $@

# Independent native image metrics; no GPU runtime required.
NATIVE_METRICS_SRCS = tests/native_metrics.c tests/native_fixtures.c \
                      tests/native_controls.c tests/native_metrics_selftest.c
NATIVE_METRICS_HEADERS = tests/native_metrics.h tests/native_tolerances.h \
                         tests/native_fixtures.h tests/native_controls.h
$(N)/test-native-metrics: $(NATIVE_METRICS_SRCS) $(NATIVE_METRICS_HEADERS) \
                         $(N_HEADERS) $(N)/librmgui.a $(N)/libckdl.a
	$(NATIVE_CC) $(RMGUI_CFLAGS) -std=c11 -Wall -Wextra -Werror -pedantic \
	    -I$(N)/include -I$(N)/include/rmgui $(NATIVE_METRICS_SRCS) \
	    $(N_LINK) -o $@
.PHONY: check-native-metrics
check-native-metrics: $(N)/test-native-metrics $(RMGUI_TEST_FONT)
	$(N)/test-native-metrics
	$(NODE) tests/native_metrics_agreement.cjs $(N)/test-native-metrics

.PHONY: check-record check-record-san
check-record: native $(RMGUI_TEST_FONT) \
              $(RECORD_DRIVERS:%=$(N)/test-target_record_%) \
              $(RECORD_FX_TESTS:%=$(N)/test-%) $(N)/test-target_record_showcase
	sh tests/target_record_core.sh '$(N)/test-target_record_core'
	sh tests/target_record_painters.sh '$(N)/test-target_record_painters' '$(RMGUI_TEST_FONT)'
	sh tests/target_record_package.sh '$(NATIVE_CC)' '$(RMGUI_CFLAGS)' \
	    '$(N)/include' '$(N)/librmgui.a' '$(N)/libckdl.a' '$(RMGUI_LDLIBS)'
	$(foreach t,$(RECORD_FX_TESTS),$(N)/test-$(t) $(FX_ARGS_$(t)) &&) true
	sh tests/target_record_showcase.sh native '$(N)/test-target_record_showcase'

check-record-san: native-san $(RMGUI_TEST_FONT) $(N)/test-target_record_core \
                  $(RECORD_DRIVERS:%=$(S)/test-target_record_%) \
                  $(RECORD_FX_TESTS:%=$(S)/test-%) $(S)/test-target_record_showcase
	sh tests/target_record_core.sh '$(N)/test-target_record_core' '$(S)/test-target_record_core'
	env ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 \
	    sh tests/target_record_painters.sh '$(S)/test-target_record_painters' '$(RMGUI_TEST_FONT)'
	$(foreach t,$(RECORD_FX_TESTS),env ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 \
	    UBSAN_OPTIONS=halt_on_error=1 $(S)/test-$(t) $(FX_ARGS_$(t)) &&) true
	sh tests/target_record_showcase.sh san '$(S)/test-target_record_showcase'

check-native: check-record
check-native-san: check-record-san

check-native: native $(RMGUI_TEST_FONT) $(N)/test-consumer \
              $(N)/test-whole-archive $(N)/test-kernel $(N)/test-faces \
              $(N)/test-stb-provider $(N)/test-stb-image-provider \
              $(N)/test-conformance $(N)/test-image_png_alloc \
              $(FX_TESTS:%=$(N)/test-%)
	sh tests/headers.sh '$(NATIVE_CC)' '$(RMGUI_CFLAGS)' $(N)/include \
	    $(RMGUI_PUBLIC_HEADERS)
	sh tests/symbols.sh '$(NATIVE_NM)' $(N)/librmgui.a
	$(MAKE) --no-print-directory check-modules
	$(N)/test-consumer
	$(N)/test-whole-archive
	$(N)/test-kernel
	$(N)/test-faces $(RMGUI_TEST_FONT)
	$(N)/test-text_flow $(RMGUI_TEST_FONT) assets/fonts/NotoSerif-Regular.ttf
	$(N)/test-stb-provider $(RMGUI_TEST_FONT)
	$(N)/test-stb-image-provider
	$(N)/test-image_png_alloc
	sh tests/conformance.sh $(N)/conformance $(N)/include/rmgui/style.h \
	    $(RMGUI_TEST_FONT) $(CONFORMANCE_FIXTURE) $(N)/test-conformance
	$(foreach t,$(FX_TESTS),$(N)/test-$(t) $(FX_ARGS_$(t)) && \
	    $(N)/test-$(t) --digest $(FX_ARGS_$(t)) > $(N)/$(t).digest &&) true

.PHONY: check-mesh
check-mesh: $(N)/test-mesh
	$(N)/test-mesh
	$(N)/test-mesh --digest > $(N)/mesh.digest
	diff -u tests/mesh.digest $(N)/mesh.digest

check-wasm: check-native wasm $(W)/test-consumer.js $(W)/test-stb-provider.js \
            $(W)/test-stb-image-provider.js \
            $(W)/test-conformance.js $(FX_TESTS:%=$(W)/test-%.js)
	sh tests/headers.sh '$(WASM_CC)' '$(RMGUI_CFLAGS)' $(W)/include \
	    $(RMGUI_PUBLIC_HEADERS)
	sh tests/symbols.sh '$(WASM_NM)' $(W)/librmgui.a
	$(NODE) $(W)/test-consumer.js
	$(NODE) $(W)/test-stb-provider.js $(RMGUI_TEST_FONT)
	$(NODE) $(W)/test-stb-image-provider.js
	sh tests/conformance.sh $(W)/conformance $(W)/include/rmgui/style.h \
	    $(RMGUI_TEST_FONT) $(CONFORMANCE_FIXTURE) \
	    $(NODE) $(W)/test-conformance.js
	sh tests/parity.sh $(N)/conformance $(W)/conformance
	$(foreach t,$(FX_TESTS),$(NODE) $(W)/test-$(t).js $(FX_ARGS_$(t)) && \
	    $(NODE) $(W)/test-$(t).js --digest $(FX_ARGS_$(t)) > $(W)/$(t).digest && \
	    cmp $(N)/$(t).digest $(W)/$(t).digest &&) true
	$(N)/test-mesh --pixel-digest > $(N)/mesh-pixels.digest
	$(NODE) $(W)/test-mesh.js --pixel-digest > $(W)/mesh-pixels.digest
	cmp $(N)/mesh-pixels.digest $(W)/mesh-pixels.digest

check-wasm-eh: check-native wasm-eh $(E)/test-consumer.js \
               $(E)/test-stb-provider.js $(E)/test-stb-image-provider.js \
               $(E)/test-conformance.js \
               $(FX_TESTS:%=$(E)/test-%.js)
	sh tests/headers.sh '$(WASM_CC)' '$(RMGUI_CFLAGS) $(RMGUI_WASM_EH_CFLAGS)' \
	    $(E)/include $(RMGUI_PUBLIC_HEADERS)
	sh tests/symbols.sh '$(WASM_NM)' $(E)/librmgui.a
	$(NODE) $(E)/test-consumer.js
	$(NODE) $(E)/test-stb-provider.js $(RMGUI_TEST_FONT)
	$(NODE) $(E)/test-stb-image-provider.js
	sh tests/conformance.sh $(E)/conformance $(E)/include/rmgui/style.h \
	    $(RMGUI_TEST_FONT) $(CONFORMANCE_FIXTURE) \
	    $(NODE) $(E)/test-conformance.js
	sh tests/parity.sh $(N)/conformance $(E)/conformance
	$(foreach t,$(FX_TESTS),$(NODE) $(E)/test-$(t).js $(FX_ARGS_$(t)) && \
	    $(NODE) $(E)/test-$(t).js --digest $(FX_ARGS_$(t)) > $(E)/$(t).digest && \
	    cmp $(N)/$(t).digest $(E)/$(t).digest &&) true
	$(N)/test-mesh --pixel-digest > $(N)/mesh-pixels.digest
	$(NODE) $(E)/test-mesh.js --pixel-digest > $(E)/mesh-pixels.digest
	cmp $(N)/mesh-pixels.digest $(E)/mesh-pixels.digest

# Every archive under the strict flags, then each package's installed
# headers (exactly the public set, each self-contained) and its symbol
# namespace (every defined global rmgui_-prefixed).
check-lib: native wasm wasm-eh windows-x86_64 macos-arm64 native-san
	sh tests/headers.sh '$(NATIVE_CC)' '$(RMGUI_CFLAGS)' $(N)/include $(RMGUI_PUBLIC_HEADERS)
	sh tests/symbols.sh '$(NATIVE_NM)' $(N)/librmgui.a
	sh tests/headers.sh '$(WASM_CC)' '$(RMGUI_CFLAGS)' $(W)/include $(RMGUI_PUBLIC_HEADERS)
	sh tests/symbols.sh '$(WASM_NM)' $(W)/librmgui.a
	sh tests/headers.sh '$(WASM_CC)' '$(RMGUI_CFLAGS) $(RMGUI_WASM_EH_CFLAGS)' $(E)/include $(RMGUI_PUBLIC_HEADERS)
	sh tests/symbols.sh '$(WASM_NM)' $(E)/librmgui.a
	@set -e; for dir in $(N) $(W) $(E) $(X) $(M) $(S); do \
	    cmp assets/unicode/UNICODE-LICENSE.txt $$dir/licenses/unicode-LICENSE.txt; \
	    grep -Eq '^licenses=(.* )?licenses/unicode-LICENSE\.txt( |$$)' \
	        $$dir/rmgui.target; \
	done

# The module registry (rmgui.mk) against the code: the declared dependency
# graph is a DAG that covers every cross-module reference, subsets build and
# run, and a program links only the modules it calls.
.PHONY: print-modules check-modules
print-modules:
	@$(foreach m,$(RMGUI_SELECT),printf '%s|%s|%s|%s\n' '$(m)' '$(strip $(RMGUI_MOD_$(m)_DEPS))' '$(strip $(RMGUI_MOD_$(m)_EXTERNAL))' '$(strip $(RMGUI_MOD_$(m)_SRCS))';)

check-modules: native $(RMGUI_TEST_FONT)
	$(MAKE) -s --no-print-directory print-modules > $(N)/modules.table
	sh tests/modules.sh '$(NATIVE_NM)' $(N)/obj $(N)/modules.table
	sh tests/module_subsets.sh '$(MAKE)' '$(NATIVE_CC)' '$(RMGUI_CFLAGS)' '$(NATIVE_NM)' \
	    $(RMGUI_TEST_FONT) $(N)

# The consumer and the effects tests under both sanitizers, each made fatal:
# UBSan recovers and exits 0 unless halt_on_error is set.
check-native-san: native-san $(RMGUI_TEST_FONT) $(S)/test-consumer \
                  $(FX_TESTS:%=$(S)/test-%)
	env ASAN_OPTIONS=halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 \
	    $(S)/test-consumer
	env ASAN_OPTIONS=halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 \
	    $(S)/test-text_flow $(RMGUI_TEST_FONT) assets/fonts/NotoSerif-Regular.ttf
	$(foreach t,$(FX_TESTS),env ASAN_OPTIONS=halt_on_error=1 \
	    UBSAN_OPTIONS=halt_on_error=1 $(S)/test-$(t) $(FX_ARGS_$(t)) &&) true

# ------------------------------------------------------------ showcase

$(N)/tests/skin_styles.o $(N)/tests/skin_chrome.o \
$(N)/tests/skin_arrange.o $(N)/tests/skin_perf.o $(N)/tests/tray_icons.o: \
    private RMGUI_CFLAGS += $(SHOWCASE_CPPFLAGS)

$(N)/showcase/%.o: showcase/%.c $(N_HEADERS) rmgui/core/skin_art_internal.h
	@mkdir -p $(@D)
	$(NATIVE_CC) $(RMGUI_CFLAGS) $(SHOWCASE_CFLAGS) -I$(N)/include \
	    -I$(N)/include/rmgui $(SHOWCASE_CPPFLAGS) -MMD -MP -c $< -o $@

$(E)/showcase/%.o: showcase/%.c $(E_HEADERS) rmgui/core/skin_art_internal.h
	@mkdir -p $(@D)
	$(WASM_CC) $(RMGUI_CFLAGS) $(RMGUI_WASM_EH_CFLAGS) $(SHOWCASE_CFLAGS) \
	    -I$(E)/include -I$(E)/include/rmgui $(SHOWCASE_CPPFLAGS) \
	    -MMD -MP -c $< -o $@

# tools/bin2c.c runs on the build machine, so NATIVE_CC builds it whatever
# the target. Every target compiles the one generated source.
$(GEN)/bin2c: tools/bin2c.c
	@mkdir -p $(@D)
	$(NATIVE_CC) $(RMGUI_CFLAGS) -o $@ tools/bin2c.c

$(SHOWCASE_FACES_SRC): $(GEN)/bin2c $(SHOWCASE_FACES) $(SHOWCASE_GLBS) $(SHOWCASE_IMAGES) Makefile
	$(GEN)/bin2c $(SHOWCASE_FACES) $(SHOWCASE_GLBS) $(SHOWCASE_IMAGES) > $@

$(N)/showcase/faces.o: $(SHOWCASE_FACES_SRC)
	@mkdir -p $(@D)
	$(NATIVE_CC) $(RMGUI_CFLAGS) -c $(SHOWCASE_FACES_SRC) -o $@

$(E)/showcase/faces.o: $(SHOWCASE_FACES_SRC)
	@mkdir -p $(@D)
	$(WASM_CC) $(RMGUI_CFLAGS) $(RMGUI_WASM_EH_CFLAGS) \
	    -c $(SHOWCASE_FACES_SRC) -o $@

$(N)/rmgui-showcase: $(N_SHOWCASE_OBJS) $(N)/librmgui.a $(N)/libckdl.a
	$(NATIVE_CC) -o $@ $(N_SHOWCASE_OBJS) $(N_LINK)

N_RECORD_SHOWCASE_OBJS = $(SHOWCASE_SRCS:%.c=$(N)/%.o) $(N)/showcase/faces.o
S_RECORD_SHOWCASE_OBJS = $(SHOWCASE_SRCS:%.c=$(S)/%.o) $(S)/showcase/faces.o
$(N)/test-target_record_showcase: tests/target_record_showcase.c \
        $(N_RECORD_SHOWCASE_OBJS) $(N)/librmgui.a $(N)/libckdl.a
	$(NATIVE_CC) $(RMGUI_CFLAGS) -Ishowcase -I$(N)/include -I$(N)/include/rmgui \
	    $(SHOWCASE_CPPFLAGS) $< $(N_RECORD_SHOWCASE_OBJS) $(RECORD_WRAP) $(N_LINK) -o $@

$(N)/test-showcase_report: tests/showcase_report.c \
        $(N_RECORD_SHOWCASE_OBJS) $(N)/librmgui.a $(N)/libckdl.a
	$(NATIVE_CC) $(RMGUI_CFLAGS) -Ishowcase -I$(N)/include -I$(N)/include/rmgui \
	    $< $(N_RECORD_SHOWCASE_OBJS) $(N_LINK) -o $@

# Keep ASan-expanded helper lifetimes in separate frames under the stack bound.
$(S)/showcase/%.o: showcase/%.c $(S_HEADERS) rmgui/core/skin_art_internal.h
	@mkdir -p $(@D)
	$(NATIVE_CC) $(RMGUI_CFLAGS) $(RMGUI_SAN_CFLAGS) $(SHOWCASE_CFLAGS) -fno-inline \
	    -I$(S)/include -I$(S)/include/rmgui $(SHOWCASE_CPPFLAGS) \
	    -MMD -MP -c $< -o $@
$(S)/showcase/faces.o: $(SHOWCASE_FACES_SRC)
	@mkdir -p $(@D)
	$(NATIVE_CC) $(RMGUI_CFLAGS) $(RMGUI_SAN_CFLAGS) -c $< -o $@
$(S)/test-target_record_showcase: tests/target_record_showcase.c \
        $(S_RECORD_SHOWCASE_OBJS) $(S)/librmgui.a $(S)/libckdl.a
	$(NATIVE_CC) $(RMGUI_CFLAGS) $(RMGUI_SAN_CFLAGS) \
	    -Ishowcase -I$(S)/include -I$(S)/include/rmgui $(SHOWCASE_CPPFLAGS) \
	    $< $(S_RECORD_SHOWCASE_OBJS) $(RECORD_WRAP) $(S_LINK) $(RMGUI_SAN_LDFLAGS) -o $@

# The showcase's CLI host on windows-x86_64: the same driver sources, faces
# and archives, statically linked (no MinGW runtime DLL beside the exe).
X_SHOWCASE_OBJS = $(SHOWCASE_CLI_SRCS:%.c=$(X)/obj/%.o) \
                  $(X)/obj/showcase/faces.o

# A static pattern rule: $(X)/obj/%.o, the library's rule, also matches
# these paths, and GNU make would take it on a tree whose headers are not
# staged yet.
X_SHOWCASE_SRC_OBJS = $(SHOWCASE_CLI_SRCS:%.c=$(X)/obj/%.o)
$(X_SHOWCASE_SRC_OBJS): $(X)/obj/showcase/%.o: showcase/%.c $(X_HEADERS) \
                                           rmgui/core/skin_art_internal.h
	@mkdir -p $(@D)
	$(WINDOWS_CC) $(RMGUI_WINDOWS_CFLAGS) $(SHOWCASE_CFLAGS) -I$(X)/include \
	    -I$(X)/include/rmgui $(SHOWCASE_CPPFLAGS) -MMD -MP -c $< -o $@

$(X)/obj/showcase/faces.o: $(SHOWCASE_FACES_SRC)
	@mkdir -p $(@D)
	$(WINDOWS_CC) $(RMGUI_WINDOWS_CFLAGS) -c $(SHOWCASE_FACES_SRC) -o $@

$(X)/rmgui-showcase.exe: $(X_SHOWCASE_OBJS) $(X)/librmgui.a $(X)/libckdl.a \
                         Makefile
	$(WINDOWS_CC) -static -o $@ $(X_SHOWCASE_OBJS) $(X_LINK)

# The showcase's CLI host on macos-arm64: the same driver sources, faces
# and archives. Nothing per-platform: no -static (Mach-O images are
# self-contained; the linker's default ad-hoc arm64 signature stays).
MS_SHOWCASE_OBJS = $(SHOWCASE_CLI_SRCS:%.c=$(M)/obj/%.o) \
                   $(M)/obj/showcase/faces.o
MS_SHOWCASE_SRC_OBJS = $(SHOWCASE_CLI_SRCS:%.c=$(M)/obj/%.o)
$(MS_SHOWCASE_SRC_OBJS): $(M)/obj/showcase/%.o: showcase/%.c $(M_HEADERS) \
                                           rmgui/core/skin_art_internal.h
	@mkdir -p $(@D)
	$(MACOS_CC) $(RMGUI_CFLAGS) $(SHOWCASE_CFLAGS) -I$(M)/include \
	    -I$(M)/include/rmgui $(SHOWCASE_CPPFLAGS) -MMD -MP -c $< -o $@

$(M)/obj/showcase/faces.o: $(SHOWCASE_FACES_SRC)
	@mkdir -p $(@D)
	$(MACOS_CC) $(RMGUI_CFLAGS) -c $(SHOWCASE_FACES_SRC) -o $@

$(M)/rmgui-showcase: $(MS_SHOWCASE_OBJS) $(M)/librmgui.a $(M)/libckdl.a \
                     Makefile
	$(MACOS_CC) -o $@ $(MS_SHOWCASE_OBJS) $(M_LINK)

# The window hosts: the showcase sources and faces with a desktop platform
# host in place of the CLI driver. They live in showcase/window/, outside
# the showcase/*.c set check-showcase requires a native object for. X11 links libX11 as pkg-config
# reports it (read only when these rules run); Win32 links the system DLLs
# MinGW ships import libraries for, statically otherwise, as a GUI-subsystem
# program with a wide-character main. Both are linked stripped (-s): each
# showcase archive stays under the publisher's asset cap. Cocoa is
# Objective-C (clang infers it from .m), linked as the macOS CLI host is,
# plus the Cocoa framework and the Objective-C runtime.
PKG_CONFIG = pkg-config
X11_CFLAGS = $(shell $(PKG_CONFIG) --cflags x11)
X11_LIBS = $(shell $(PKG_CONFIG) --libs x11)
N_WINDOW_OBJS = $(SHOWCASE_SRCS:%.c=$(N)/%.o) $(N)/showcase/window/rmgui_host_x11.o \
                $(N)/showcase/faces.o
X_WINDOW_OBJS = $(SHOWCASE_SRCS:%.c=$(X)/obj/%.o) \
                $(X)/obj/showcase/window/rmgui_host_win32.o $(X)/obj/showcase/faces.o
M_WINDOW_OBJS = $(SHOWCASE_SRCS:%.c=$(M)/obj/%.o) \
                $(M)/obj/showcase/window/rmgui_host_cocoa.o $(M)/obj/showcase/faces.o

$(N)/showcase/window/rmgui_host_x11.o: showcase/window/rmgui_host_x11.c $(N_HEADERS)
	@mkdir -p $(@D)
	$(NATIVE_CC) $(RMGUI_CFLAGS) $(SHOWCASE_CFLAGS) $(X11_CFLAGS) -I$(N)/include \
	    $(SHOWCASE_CPPFLAGS) -MMD -MP -c $< -o $@

$(X)/obj/showcase/window/rmgui_host_win32.o: showcase/window/rmgui_host_win32.c \
                                              $(X_HEADERS)
	@mkdir -p $(@D)
	$(WINDOWS_CC) $(RMGUI_WINDOWS_CFLAGS) $(SHOWCASE_CFLAGS) -I$(X)/include \
	    $(SHOWCASE_CPPFLAGS) -MMD -MP -c $< -o $@

$(M)/obj/showcase/window/rmgui_host_cocoa.o: showcase/window/rmgui_host_cocoa.m \
                                             $(M_HEADERS)
	@mkdir -p $(@D)
	$(MACOS_CC) $(RMGUI_CFLAGS) $(SHOWCASE_CFLAGS) -I$(M)/include \
	    $(SHOWCASE_CPPFLAGS) -MMD -MP -c $< -o $@

$(N)/rmgui-showcase-window: $(N_WINDOW_OBJS) $(N)/librmgui.a $(N)/libckdl.a Makefile
	$(NATIVE_CC) -s -o $@ $(N_WINDOW_OBJS) $(N_LINK) $(X11_LIBS)

$(X)/rmgui-showcase-window.exe: $(X_WINDOW_OBJS) $(X)/librmgui.a $(X)/libckdl.a \
                                Makefile
	$(WINDOWS_CC) -static -s -mwindows -municode -o $@ $(X_WINDOW_OBJS) $(X_LINK) \
	    -luser32 -lgdi32 -lcomdlg32

$(M)/rmgui-showcase-window: $(M_WINDOW_OBJS) $(M)/librmgui.a $(M)/libckdl.a Makefile
	$(MACOS_CC) -o $@ $(M_WINDOW_OBJS) $(M_LINK) -framework Cocoa -lobjc

# The window gate's probe: plain Xlib (no XTest) and Xfixes, which reads the
# cursor the server shows; no library.
$(N)/window-probe: tests/window_probe.c
	@mkdir -p $(@D)
	$(NATIVE_CC) $(RMGUI_CFLAGS) $(X11_CFLAGS) -o $@ tests/window_probe.c $(X11_LIBS) \
	    $(shell $(PKG_CONFIG) --libs xfixes)

# emcc writes rmgui-showcase.wasm beside the .js it is asked for; the .js
# locates it by its own URL.
$(SHOWCASE_WEB)/rmgui-showcase.js: $(E_SHOWCASE_OBJS) $(E)/librmgui.a \
                                   $(E)/libckdl.a showcase/rmgui_showcase.h $(SHOWCASE_TEST_OBJS) Makefile
	@mkdir -p $(@D)
	$(WASM_CC) -O2 $(RMGUI_WASM_EH_LDFLAGS) $(SHOWCASE_WEB_LDFLAGS) -o $@ \
	    $(SHOWCASE_TEST_OBJS) $(E_SHOWCASE_OBJS) $(E_LINK)

E_SHOWCASE_GPU_OBJS = $(E)/showcase/gpu/rmgui_showcase_gpu.o \
    $(E)/showcase/gpu/rmgui_showcase_native.o \
    $(E)/showcase/gpu/rmgui_showcase_native_mesh.o

$(E)/showcase/gpu/%.o: showcase/gpu/%.c \
                      showcase/gpu/rmgui_showcase_gpu_pools.h \
                      showcase/gpu/rmgui_showcase_native.h \
                      showcase/rmgui_showcase.h $(E_HEADERS)
	@mkdir -p $(@D)
	$(WASM_CC) $(RMGUI_CFLAGS) $(RMGUI_WASM_EH_CFLAGS) -DSOKOL_GLES3 \
	    -I$(E)/include -isystem vendor/sokol -MMD -MP -c $< -o $@

$(SHOWCASE_WEB)/rmgui-gpu.js: $(SHOWCASE_TEST_OBJS) $(E_SHOWCASE_GPU_OBJS) \
                             $(E_SHOWCASE_OBJS) $(E)/librmgui.a $(E)/libckdl.a \
                             showcase/rmgui_showcase.h Makefile
	@mkdir -p $(@D)
	$(WASM_CC) -O2 $(RMGUI_WASM_EH_LDFLAGS) \
	    $(filter-out -sEXPORTED_FUNCTIONS=% -sINITIAL_MEMORY=%,$(SHOWCASE_WEB_LDFLAGS)) -sINITIAL_MEMORY=104MB \
	    -sEXPORTED_FUNCTIONS=$(SHOWCASE_EXPORTS)$(SHOWCASE_TEST_EXPORTS),_rmgui_showcase_gpu_init,_rmgui_showcase_gpu_present,_rmgui_showcase_gpu_shutdown,_rmgui_showcase_gpu_diagnostic,_rmgui_showcase_gpu_info,_rmgui_showcase_gpu_control,_rmgui_showcase_gpu_inspect \
	    -sUSE_WEBGL2=1 -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2 -sFULL_ES3=1 \
	    -o $@ $(SHOWCASE_TEST_OBJS) $(E_SHOWCASE_GPU_OBJS) $(E_SHOWCASE_OBJS) $(E_LINK)

$(SHOWCASE_WEB)/index.html $(SHOWCASE_WEB)/rmgui.js $(SHOWCASE_WEB)/gpu.html: $(SHOWCASE_WEB)/%: web/%
	@mkdir -p $(@D)
	cp $< $@

# The notices of everything the module carries: the archives' and the faces'.
$(SHOWCASE_WEB)/licenses/noto-OFL.txt: assets/fonts/OFL.txt \
                                       $(E)/rmgui.target
	@mkdir -p $(@D)
	cp $(E)/licenses/* $(@D)/
	cp assets/fonts/OFL.txt $@

showcase-native: $(N)/rmgui-showcase

showcase-web: $(SHOWCASE_WEB)/rmgui-showcase.js $(SHOWCASE_WEB)/index.html \
              $(SHOWCASE_WEB)/rmgui.js $(SHOWCASE_WEB)/licenses/noto-OFL.txt \
              $(SHOWCASE_WEB)/rmgui-gpu.js $(SHOWCASE_WEB)/gpu.html

$(E)/tests/gpu_showcase_mesh.o: rmgui/mesh/mesh_paint.c rmgui/mesh/mesh_render.h
-include $(E)/tests/gpu_showcase_mesh.d

.PHONY: showcase-web-gate
showcase-web-gate:
	$(MAKE) SHOWCASE_WEB=build/showcase-web-gate SHOWCASE_TEST_EDGES=1 showcase-web

$(N)/test-skin_styles: $(N)/tests/skin_styles.o \
                     $(SHOWCASE_SRCS:%.c=$(N)/%.o) $(N)/showcase/faces.o \
                     $(N)/librmgui.a $(N)/libckdl.a Makefile
	$(NATIVE_CC) -Wl,--wrap=rmgui_skin_paint -Wl,--wrap=rmgui_skin_paint_to -o $@ \
	    $(N)/tests/skin_styles.o $(SHOWCASE_SRCS:%.c=$(N)/%.o) \
	    $(N)/showcase/faces.o $(N_LINK)

$(N)/test-skin_chrome: $(N)/tests/skin_chrome.o \
                     $(SHOWCASE_SRCS:%.c=$(N)/%.o) $(N)/showcase/faces.o \
                     $(N)/librmgui.a $(N)/libckdl.a Makefile
	$(NATIVE_CC) -o $@ $(N)/tests/skin_chrome.o \
	    $(SHOWCASE_SRCS:%.c=$(N)/%.o) $(N)/showcase/faces.o $(N_LINK)

$(N)/test-skin_perf: $(N)/tests/skin_perf.o \
                    $(SHOWCASE_SRCS:%.c=$(N)/%.o) $(N)/showcase/faces.o \
                    $(N)/librmgui.a $(N)/libckdl.a Makefile
	$(NATIVE_CC) -Wl,--wrap=rmgui__fill_sprite,--wrap=rmgui_skin_cache_create,--wrap=rmgui_skin_cache_clear \
	    -Wl,--wrap=rmgui_layout_arrange,--wrap=rmgui_font_measure_layout,--wrap=paint_frame,--wrap=paint_whole,--wrap=build_page \
	    -Wl,--wrap=rmgui_fb_blit_filtered,--wrap=rmgui__blur_cpu,--wrap=rmgui__fb_composite \
	    -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free,--wrap=rmgui_layer_alloc \
	    -o $@ $(N)/tests/skin_perf.o \
	    $(SHOWCASE_SRCS:%.c=$(N)/%.o) $(N)/showcase/faces.o $(N_LINK)

.PHONY: bench-skins
bench-skins: $(N)/test-skin_perf
	$(N)/test-skin_perf

.PHONY: bench-skins-growth
bench-skins-growth: $(N)/test-skin_perf
	$(N)/test-skin_perf --growth

.PHONY: bench-skins-large
bench-skins-large: $(N)/test-skin_perf
	$(N)/test-skin_perf --large

.PHONY: check-skins-damage
check-skins-damage: showcase-native $(N)/test-skin_perf
	$(NODE) tests/skin_perf.cjs damage $(N)/rmgui-showcase
	$(N)/test-skin_perf --damage

$(N)/test-skin_arrange: $(N)/tests/skin_arrange.o \
                     $(SHOWCASE_SRCS:%.c=$(N)/%.o) $(N)/showcase/faces.o \
                     $(N)/librmgui.a $(N)/libckdl.a Makefile
	$(NATIVE_CC) -Wl,--wrap=rmgui_skin_paint -Wl,--wrap=rmgui_skin_paint_to -o $@ $(N)/tests/skin_arrange.o \
	    $(SHOWCASE_SRCS:%.c=$(N)/%.o) $(N)/showcase/faces.o $(N_LINK)

$(N)/test-tray_icons: $(N)/tests/tray_icons.o \
                     $(SHOWCASE_SRCS:%.c=$(N)/%.o) $(N)/showcase/faces.o \
                     $(N)/librmgui.a $(N)/libckdl.a Makefile
	$(NATIVE_CC) -Wl,--wrap=rmgui_mesh_large_paint,--wrap=rmgui_fb_fill_rect,--wrap=desktop_tiger_arrange,--wrap=desktop_vista_arrange -o $@ $(N)/tests/tray_icons.o \
	    $(SHOWCASE_SRCS:%.c=$(N)/%.o) $(N)/showcase/faces.o $(N_LINK)

check-tray-icons: $(N)/test-tray_icons
	$(N)/test-tray_icons

.PHONY: check-tray-icons

check-skin-styles: showcase-native $(N)/test-skin_styles
	$(N)/test-skin_styles

.PHONY: check-skin-styles

check-showcase: showcase-native $(SHOWCASE_FACES) $(N)/test-skin_styles $(N)/test-skin_chrome $(N)/test-skin_arrange check-tray-icons $(N)/test-showcase_report
	$(N)/test-showcase_report
	$(N)/test-skin_arrange --geometry
	sh tests/showcase.sh $(N)/showcase-check '$(NATIVE_NM)' '$(NATIVE_CC)' $(N) \
	    $(N)/rmgui-showcase --quiet-check --damage-check
	$(N)/test-skin_styles
	$(N)/test-skin_chrome
	$(N)/test-skin_arrange
	sh tests/skin_chrome.sh

check-window: showcase-native showcase-x11 $(N)/window-probe
	sh tests/window.sh $(N)/window-check $(N)/rmgui-showcase-window \
	    $(N)/rmgui-showcase $(N)/window-probe

clean:
	rm -rf build

showcase-windows: $(X)/rmgui-showcase.exe

showcase-macos-arm64: $(M)/rmgui-showcase

showcase-macos-arm64-window: $(M)/rmgui-showcase-window

showcase-x11: $(N)/rmgui-showcase-window

showcase-win32: $(X)/rmgui-showcase-window.exe

# The compile database for clangd and any other compile_commands.json
# reader: every source that builds into build/native, with rmgui.mk's
# flags plus -I$(N)/include, the staged public headers the tests and the
# showcase include as <rmgui/...>. Depending on $(N_HEADERS) stages them
# before the database names them. Convenience only - the build never
# reads it.
COMPILE_COMMAND_SRCS = $(CKDL_SRCS) $(RMGUI_SRCS) $(SHOWCASE_CLI_SRCS) \
                       showcase/window/rmgui_host_x11.c tests/window_probe.c \
                       tests/consumer.c tests/kernel.c tests/faces.c \
                       tests/stb_provider.c tests/stb_image_provider.c \
                       $(CONFORMANCE_SRCS) \
                       $(FX_TESTS:%=tests/%.c)
compile-commands: $(N_HEADERS)
	sh tools/compile_commands.sh '$(NATIVE_CC)' '$(RMGUI_CFLAGS)' \
	    '$(RMGUI_CPPFLAGS) -I$(N)/include' $(COMPILE_COMMAND_SRCS)

# The header contracts and README as browsable HTML. Doxygen is the one
# tool this Makefile does not ship. The Doxyfile reads the input set and
# version from the environment: rmgui.mk's public headers, and the version
# rmgui/rmgui.h defines.
docs:
	@command -v doxygen >/dev/null 2>&1 || { \
	    echo "docs: doxygen is not installed (renders the header contracts to build/docs/html)" >&2; \
	    exit 1; }
	RMGUI_PUBLIC_HEADERS='$(RMGUI_PUBLIC_HEADERS)' \
	RMGUI_VERSION_STRING="$$(sed -n 's/^#define RMGUI_VERSION_STRING "\(.*\)"$$/\1/p' rmgui/rmgui.h)" \
	    doxygen Doxyfile
	@echo "docs: build/docs/html/index.html"

.PHONY: all native wasm wasm-eh windows-x86_64 macos-arm64 native-san check-native \
        check-wasm check-wasm-eh check-native-san check-lib \
        showcase-native showcase-web showcase-windows showcase-macos-arm64 check-showcase \
        showcase-x11 showcase-win32 showcase-macos-arm64-window check-window \
        compile-commands docs clean
.DELETE_ON_ERROR:

-include $(N_LIB_OBJS:.o=.d) $(N_CKDL_OBJS:.o=.d) \
         $(W_LIB_OBJS:.o=.d) $(W_CKDL_OBJS:.o=.d) \
         $(E_LIB_OBJS:.o=.d) $(E_CKDL_OBJS:.o=.d) \
         $(X_LIB_OBJS:.o=.d) $(X_CKDL_OBJS:.o=.d) \
         $(M_LIB_OBJS:.o=.d) $(M_CKDL_OBJS:.o=.d) \
         $(S_LIB_OBJS:.o=.d) $(S_CKDL_OBJS:.o=.d) \
         $(N_CONFORMANCE_OBJS:.o=.d) $(W_CONFORMANCE_OBJS:.o=.d) \
         $(E_CONFORMANCE_OBJS:.o=.d) \
         $(N_SHOWCASE_OBJS:.o=.d) $(E_SHOWCASE_OBJS:.o=.d) \
         $(E)/showcase/gpu/rmgui_showcase_gpu.d \
         $(N)/showcase/window/rmgui_host_x11.d \
         $(X)/obj/showcase/window/rmgui_host_win32.d \
         $(M)/obj/showcase/window/rmgui_host_cocoa.d \
         $(N)/tests/consumer.d $(N)/tests/kernel.d $(N)/tests/faces.d \
         $(N)/tests/stb_provider.d $(N)/tests/stb_image_provider.d \
         $(W)/tests/consumer.d $(W)/tests/stb_provider.d \
         $(W)/tests/stb_image_provider.d $(E)/tests/consumer.d \
         $(E)/tests/stb_provider.d $(E)/tests/stb_image_provider.d \
         $(S)/tests/consumer.d \
         $(N)/tests/skin_arrange.d $(N)/tests/skin_styles.d \
         $(N)/tests/skin_chrome.d $(N)/tests/tray_icons.d \
         $(foreach t,$(N) $(W) $(E) $(S),$(FX_TESTS:%=$(t)/tests/%.d))

# ---------------------------------------------------------- Sokol GPU

GPU_PACKAGE_DIRS = $(N) $(W) $(E) $(X) $(M) $(S)
GPU_OBJS = $(addsuffix /obj/rmgui/gpu/gpu_sokol.o,$(GPU_PACKAGE_DIRS))
GPU_MESH_OBJS = $(addsuffix /obj/rmgui/gpu/gpu_mesh.o,$(GPU_PACKAGE_DIRS))
GPU_CLOUD_OBJS = $(addsuffix /obj/rmgui/gpu/gpu_cloud_orb.o,$(GPU_PACKAGE_DIRS))
GPU_STORE_OBJS = $(foreach d,$(GPU_PACKAGE_DIRS),$(patsubst %.c,$(d)/obj/%.o,rmgui/gpu/native_resources.c rmgui/gpu/native_atlas.c))
GPU_NATIVE_OBJS = $(foreach d,$(GPU_PACKAGE_DIRS),$(patsubst %.c,$(d)/obj/%.o,$(filter rmgui/gpu/native_gpu.c rmgui/gpu/native_registry.c rmgui/gpu/native_frame.c rmgui/gpu/native_batch.c rmgui/gpu/native_backend.c rmgui/gpu/native_geometry.c,$(RMGUI_SRCS))))
GPU_NATIVE_OBJS += $(foreach d,$(GPU_PACKAGE_DIRS),$(d)/obj/rmgui/gpu/native_text.o)
GPU_NATIVE_OBJS += $(foreach d,$(GPU_PACKAGE_DIRS),$(patsubst %.c,$(d)/obj/%.o,rmgui/gpu/native_gradient.c rmgui/gpu/native_image.c rmgui/gpu/native_sprites.c))
GPU_NATIVE_OBJS += $(foreach d,$(GPU_PACKAGE_DIRS),$(patsubst %.c,$(d)/obj/%.o,rmgui/gpu/native_effects.c rmgui/gpu/native_blur.c rmgui/gpu/native_layer.c))
GPU_NATIVE_CONFIG = $(addsuffix /native-gpu.config,$(GPU_PACKAGE_DIRS))
GPU_METADATA = $(addsuffix /rmgui.target,$(GPU_PACKAGE_DIRS))
GPU_HEADERS = $(foreach d,$(GPU_PACKAGE_DIRS),$(addprefix $(d)/include/rmgui/,gpu_sokol.h gpu_mesh.h gpu_cloud_orb.h native_gpu.h))
GPU_CONFIG = $(addsuffix /gpu-sokol.shader,$(GPU_PACKAGE_DIRS))
ifeq ($(origin RMGUI_GPU_SHADER),undefined)
$(M)/obj/rmgui/gpu/gpu_sokol.o $(M)/obj/rmgui/gpu/gpu_mesh.o \
$(M)/obj/rmgui/gpu/gpu_cloud_orb.o $(M)/rmgui.target \
$(M)/gpu-sokol.shader: RMGUI_GPU_SHADER = 410_300es
endif
export RMGUI_GPU_SHADER ?= 430_300es
SOKOL_SHDC ?= build/tools/sokol-shdc

$(GPU_OBJS): private RMGUI_CFLAGS += -isystem vendor/sokol \
    -DRMGUI_GPU_SHADER_HEADER=\"gpu_sokol_glsl$(RMGUI_GPU_SHADER).h\" \
    -DRMGUI_GPU_SHADER_DESC=rmgui_gpu$(firstword $(subst _, ,$(RMGUI_GPU_SHADER)))_quad_shader_desc
$(GPU_OBJS): rmgui/gpu/gpu_sokol.h vendor/sokol/sokol_gfx.h \
             rmgui/gpu/gpu_sokol_glsl430_300es.h \
             rmgui/gpu/gpu_sokol_glsl410_300es.h Makefile
$(GPU_MESH_OBJS): private RMGUI_CFLAGS += -isystem vendor/sokol \
    -DRMGUI_GPU_MESH_SHADER_HEADER=\"gpu_mesh_glsl$(RMGUI_GPU_SHADER).h\" \
    -DRMGUI_GPU_MESH_SHADER_DESC=rmgui_gpu_mesh$(firstword $(subst _, ,$(RMGUI_GPU_SHADER)))_mesh_shader_desc
$(GPU_MESH_OBJS): rmgui/gpu/gpu_mesh.h vendor/sokol/sokol_gfx.h \
                  rmgui/gpu/gpu_mesh_glsl430_300es.h \
                  rmgui/gpu/gpu_mesh_glsl410_300es.h Makefile
$(GPU_MESH_OBJS): %/obj/rmgui/gpu/gpu_mesh.o: %/gpu-sokol.shader
$(GPU_STORE_OBJS) $(GPU_NATIVE_OBJS): private RMGUI_CFLAGS += -isystem vendor/sokol
$(GPU_STORE_OBJS) $(GPU_NATIVE_OBJS): rmgui/gpu/native_resources.h \
    rmgui/gpu/native_gpu.h vendor/sokol/sokol_gfx.h Makefile
ifeq ($(RMGUI_NATIVE_GPU),1)
$(GPU_NATIVE_OBJS): rmgui/gpu/native_gpu.h rmgui/gpu/native_internal.h
$(GPU_NATIVE_OBJS): rmgui/gpu/native_frame.h
$(GPU_NATIVE_OBJS): rmgui/gpu/native_effects.h rmgui/gpu/native_blur.h
$(filter %/obj/rmgui/gpu/native_backend.o,$(GPU_NATIVE_OBJS)): \
    rmgui/gpu/native_programs_glsl410_300es.h rmgui/gpu/native_programs_glsl330.h
$(filter %/obj/rmgui/gpu/native_gradient.o %/obj/rmgui/gpu/native_image.o %/obj/rmgui/gpu/native_geometry.o,$(GPU_NATIVE_OBJS)): rmgui/gpu/native_programs_glsl410_300es.h rmgui/gpu/native_programs_glsl330.h
$(filter %/obj/rmgui/gpu/native_effects.o %/obj/rmgui/gpu/native_blur.o,$(GPU_NATIVE_OBJS)): rmgui/gpu/native_programs_glsl410_300es.h rmgui/gpu/native_programs_glsl330.h
endif
$(GPU_CLOUD_OBJS): private RMGUI_CFLAGS += -isystem vendor/sokol \
    -DRMGUI_GPU_CLOUD_ORB_SHADER_HEADER=\"gpu_cloud_orb_glsl$(RMGUI_GPU_SHADER).h\" \
    -DRMGUI_GPU_CLOUD_ORB_SHADER_DESC=rmgui_gpu_cloud_orb$(firstword $(subst _, ,$(RMGUI_GPU_SHADER)))_orb_shader_desc
$(GPU_CLOUD_OBJS): rmgui/gpu/gpu_cloud_orb.h vendor/sokol/sokol_gfx.h \
                   rmgui/gpu/gpu_cloud_orb_glsl430_300es.h \
                   rmgui/gpu/gpu_cloud_orb_glsl410_300es.h Makefile
$(GPU_CLOUD_OBJS): %/obj/rmgui/gpu/gpu_cloud_orb.o: %/gpu-sokol.shader
$(GPU_METADATA): vendor/sokol/sokol_gfx.h \
                 rmgui/gpu/gpu_sokol_glsl430_300es.h \
                 rmgui/gpu/gpu_sokol_glsl410_300es.h Makefile
$(GPU_OBJS): %/obj/rmgui/gpu/gpu_sokol.o: %/gpu-sokol.shader
$(GPU_METADATA): %/rmgui.target: %/gpu-sokol.shader
$(GPU_METADATA): rmgui/gpu/native_programs.glsl
$(addsuffix /librmgui.a,$(GPU_PACKAGE_DIRS)): %/librmgui.a: %/native-gpu.config
$(GPU_METADATA): %/rmgui.target: %/native-gpu.config

$(GPU_NATIVE_CONFIG): gpu-sokol-force
	@mkdir -p $(@D)
	@printf '%s\n' '$(RMGUI_NATIVE_GPU)' > $@.tmp; \
	    if cmp -s $@.tmp $@; then rm -f $@.tmp; else mv $@.tmp $@; fi

$(GPU_CONFIG): gpu-sokol-force
	@mkdir -p $(@D)
	@printf '%s\n' '$(RMGUI_GPU_SHADER)' > $@.tmp; \
	    if cmp -s $@.tmp $@; then rm -f $@.tmp; else mv $@.tmp $@; fi

$(foreach d,$(GPU_PACKAGE_DIRS),$(d)/include/rmgui/gpu_sokol.h): rmgui/gpu/gpu_sokol.h
	@mkdir -p $(@D)
	cp $< $@
$(foreach d,$(GPU_PACKAGE_DIRS),$(d)/include/rmgui/gpu_mesh.h): rmgui/gpu/gpu_mesh.h
	@mkdir -p $(@D)
	cp $< $@
$(foreach d,$(GPU_PACKAGE_DIRS),$(d)/include/rmgui/gpu_cloud_orb.h): rmgui/gpu/gpu_cloud_orb.h
	@mkdir -p $(@D)
	cp $< $@
$(foreach d,$(GPU_PACKAGE_DIRS),$(d)/include/rmgui/native_gpu.h): rmgui/gpu/native_gpu.h
	@mkdir -p $(@D)
	cp $< $@

GPU_PROVIDER_OBJS = $(addsuffix /tests/gpu_sokol_provider.o,$(GPU_PACKAGE_DIRS))
$(GPU_PROVIDER_OBJS): private RMGUI_CFLAGS += -isystem vendor/sokol
$(GPU_PROVIDER_OBJS): vendor/sokol/sokol_gfx.h
$(N)/test-whole-archive: $(N)/tests/gpu_sokol_provider.o
$(N)/test-whole-archive: private RMGUI_LDLIBS += $(N)/tests/gpu_sokol_provider.o

$(X)/tests/%.o: tests/%.c $(X_HEADERS)
	@mkdir -p $(@D)
	$(WINDOWS_CC) $(RMGUI_WINDOWS_CFLAGS) -I$(X)/include -MMD -MP -c $< -o $@

$(M)/tests/%.o: tests/%.c $(M_HEADERS)
	@mkdir -p $(@D)
	$(MACOS_CC) $(RMGUI_CFLAGS) -I$(M)/include -MMD -MP -c $< -o $@

$(W)/test-whole-archive.js: $(W)/tests/consumer.o $(W)/tests/gpu_sokol_provider.o \
                            $(W)/librmgui.a $(W)/libckdl.a
	$(WASM_CC) -O2 $(WASM_TEST_LDFLAGS) -o $@ $(W)/tests/consumer.o \
	    -Wl,--whole-archive $(W)/librmgui.a $(W)/libckdl.a \
	    -Wl,--no-whole-archive $(W)/tests/gpu_sokol_provider.o $(RMGUI_LDLIBS)

$(E)/test-whole-archive.js: $(E)/tests/consumer.o $(E)/tests/gpu_sokol_provider.o \
                            $(E)/librmgui.a $(E)/libckdl.a
	$(WASM_CC) -O2 $(RMGUI_WASM_EH_LDFLAGS) $(WASM_TEST_LDFLAGS) -o $@ \
	    $(E)/tests/consumer.o -Wl,--whole-archive $(E)/librmgui.a $(E)/libckdl.a \
	    -Wl,--no-whole-archive $(E)/tests/gpu_sokol_provider.o $(RMGUI_LDLIBS)

$(X)/test-whole-archive.exe: $(X)/tests/consumer.o $(X)/tests/gpu_sokol_provider.o \
                             $(X)/librmgui.a $(X)/libckdl.a
	$(WINDOWS_CC) -o $@ $(X)/tests/consumer.o \
	    -Wl,--whole-archive $(X)/librmgui.a $(X)/libckdl.a \
	    -Wl,--no-whole-archive $(X)/tests/gpu_sokol_provider.o $(RMGUI_LDLIBS)

$(M)/test-whole-archive: $(M)/tests/consumer.o $(M)/tests/gpu_sokol_provider.o \
                         $(M)/librmgui.a $(M)/libckdl.a
	$(MACOS_CC) -o $@ $(M)/tests/consumer.o -Wl,-all_load \
	    $(M)/librmgui.a $(M)/libckdl.a $(M)/tests/gpu_sokol_provider.o $(RMGUI_LDLIBS)

$(N)/test-gpu-sokol: tests/gpu_sokol.c $(N_HEADERS) \
                     $(N)/librmgui.a $(N)/libckdl.a Makefile
	$(NATIVE_CC) $(RMGUI_CFLAGS) -I$(N)/include -isystem vendor/sokol \
	    -o $@ tests/gpu_sokol.c $(N_LINK) -lEGL -lGL

$(N)/test-gpu-sokol-gles3: tests/gpu_sokol.c $(N_HEADERS) \
                           $(N)/librmgui.a $(N)/libckdl.a Makefile
	$(NATIVE_CC) $(RMGUI_CFLAGS) -DSOKOL_GLES3 -I$(N)/include \
	    -isystem vendor/sokol -o $@ tests/gpu_sokol.c $(N_LINK) -lEGL -lGLESv2

check-gpu-sokol-shaders:
	SOKOL_SHDC='$(SOKOL_SHDC)' sh tools/sokol-shaders.sh --check
	sh tests/gpu_sokol_metadata.sh '$(NATIVE_CC)'

check-gpu-sokol: native showcase-native $(N)/test-gpu-sokol \
                 check-gpu-sokol-shaders check-gpu-sokol-native
	sh tests/gpu_sokol.sh $(N)/test-gpu-sokol $(N)/rmgui-showcase

check-gpu-sokol-gles3: native showcase-native $(N)/test-gpu-sokol-gles3 \
                        check-gpu-sokol-shaders
	sh tests/gpu_sokol.sh $(N)/test-gpu-sokol-gles3 $(N)/rmgui-showcase

check-gpu-sokol-d3d11:
	sh tests/gpu_sokol_native.sh d3d11 '$(WINDOWS_CC)'

check-gpu-sokol-metal:
	sh tests/gpu_sokol_native.sh metal '$(MACOS_CC)'

check-gpu-sokol-native: check-gpu-sokol-d3d11 check-gpu-sokol-metal

CHROMIUM ?= chromium
check-gpu-sokol-webgl2: wasm showcase-native check-gpu-sokol-shaders
	sh tests/gpu_sokol.sh --webgl2 $(N)/rmgui-showcase '$(WASM_CC)' '$(CHROMIUM)'

.PHONY: check-gpu-sokol-webgl2

.PHONY: check-gpu-sokol check-gpu-sokol-gles3 check-gpu-sokol-shaders gpu-sokol-force
.PHONY: check-gpu-sokol-native check-gpu-sokol-d3d11 check-gpu-sokol-metal
-include $(N)/tests/gpu_sokol_provider.d

# ---------------------------------------------------------- Cel GPU mesh

GPU_MESH_ALLOC_WRAP = -DRMGUI_GPU_MESH_WRAP_ALLOC \
    -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free

$(N)/test-gpu-mesh: tests/gpu_mesh.c $(N_HEADERS) \
                    $(N)/librmgui.a $(N)/libckdl.a Makefile
	$(NATIVE_CC) $(RMGUI_CFLAGS) $(GPU_MESH_ALLOC_WRAP) -I$(N)/include \
	    -isystem vendor/sokol -o $@ tests/gpu_mesh.c $(N_LINK) -lEGL -lGL

$(N)/test-gpu-mesh-gles3: tests/gpu_mesh.c $(N_HEADERS) \
                          $(N)/librmgui.a $(N)/libckdl.a Makefile
	$(NATIVE_CC) $(RMGUI_CFLAGS) $(GPU_MESH_ALLOC_WRAP) -DSOKOL_GLES3 \
	    -I$(N)/include -isystem vendor/sokol -o $@ tests/gpu_mesh.c \
	    $(N_LINK) -lEGL -lGLESv2

check-gpu-mesh: native $(N)/test-gpu-mesh check-gpu-sokol-shaders
	sh tests/gpu_mesh.sh $(N)/test-gpu-mesh

check-gpu-mesh-gles3: native $(N)/test-gpu-mesh-gles3 check-gpu-sokol-shaders
	sh tests/gpu_mesh.sh $(N)/test-gpu-mesh-gles3

check-gpu-mesh-webgl2: wasm check-gpu-sokol-shaders
	sh tests/gpu_mesh.sh --webgl2 '$(WASM_CC)' '$(CHROMIUM)'

.PHONY: check-gpu-mesh check-gpu-mesh-gles3 check-gpu-mesh-webgl2

# ---------------------------------------------------------- Native GPU

ifeq ($(RMGUI_NATIVE_GPU),1)
$(N)/test-native-skeleton: tests/native_skeleton.c tests/gpu_harness.c \
                         showcase/gpu/rmgui_showcase_gpu_pools.h $(N_HEADERS) \
                         $(N)/librmgui.a $(N)/libckdl.a Makefile
	$(NATIVE_CC) $(RMGUI_CFLAGS) $(RMGUI_CPPFLAGS) -I$(N)/include \
	    -isystem vendor/sokol -DGPU_WRAP_ALLOC \
	    -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc \
	    -o $@ tests/native_skeleton.c $(N_LINK) -lEGL -lGL -ldl

check-native-skeleton: native $(N)/test-native-skeleton
	$(N)/test-native-skeleton

$(N)/test-native-source-generation: tests/native_source_generation.c tests/gpu_harness.c \
        $(N_HEADERS) $(N)/librmgui.a $(N)/libckdl.a
	$(NATIVE_CC) $(RMGUI_CFLAGS) $(RMGUI_CPPFLAGS) -I$(N)/include \
	    -isystem vendor/sokol $< $(N_LINK) -lEGL -lGL -ldl -o $@
$(S)/test-native-source-generation: tests/native_source_generation.c tests/gpu_harness.c \
        $(S_HEADERS) $(S)/librmgui.a $(S)/libckdl.a
	$(NATIVE_CC) $(RMGUI_CFLAGS) $(RMGUI_SAN_CFLAGS) $(RMGUI_CPPFLAGS) \
	    -I$(S)/include -isystem vendor/sokol $< $(S_LINK) $(RMGUI_SAN_LDFLAGS) \
	    -lEGL -lGL -ldl -o $@
.PHONY: check-source-generation
check-source-generation: $(N)/test-native-source-generation
	env LIBGL_ALWAYS_SOFTWARE=1 $(N)/test-native-source-generation
	$(MAKE) N=build/native-ndebug NATIVE_CC='$(NATIVE_CC) -DNDEBUG' \
	    build/native-ndebug/test-native-source-generation
	env LIBGL_ALWAYS_SOFTWARE=1 build/native-ndebug/test-native-source-generation

$(N)/test-native-frame: tests/native_frame.c tests/gpu_harness.c \
        tests/native_fixtures.c tests/native_surfaces.c tests/native_metrics.c $(NATIVE_METRICS_HEADERS) \
        $(N_HEADERS) $(N)/librmgui.a $(N)/libckdl.a Makefile
	$(NATIVE_CC) $(RMGUI_CFLAGS) $(RMGUI_CPPFLAGS) -std=c11 -Wall -Wextra -Werror -pedantic \
	    -I$(N)/include -isystem vendor/sokol -DGPU_WRAP_ALLOC \
	    -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc \
	    -o $@ tests/native_frame.c tests/native_metrics.c $(N_LINK) -lEGL -lGL -ldl

$(N)/test-native-frame-gles3: tests/native_frame.c tests/gpu_harness.c \
        tests/native_fixtures.c tests/native_surfaces.c tests/native_metrics.c $(NATIVE_METRICS_HEADERS) \
        $(N_HEADERS) $(N)/librmgui.a $(N)/libckdl.a Makefile
	$(NATIVE_CC) $(RMGUI_CFLAGS) $(RMGUI_CPPFLAGS) -std=c11 -Wall -Wextra -Werror -pedantic \
	    -I$(N)/include -isystem vendor/sokol -DGPU_WRAP_ALLOC -DSOKOL_GLES3 \
	    -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc \
	    -o $@ tests/native_frame.c tests/native_metrics.c $(N_LINK) -lEGL -lGLESv2 -ldl

check-native-frame: native $(N)/test-native-frame $(N)/test-native-frame-gles3
	env LIBGL_ALWAYS_SOFTWARE=1 $(N)/test-native-frame
	env LIBGL_ALWAYS_SOFTWARE=1 $(N)/test-native-frame-gles3

$(N)/test-native-text: tests/native_text.c tests/gpu_harness.c \
        tests/native_fixtures.c tests/native_metrics.c $(NATIVE_METRICS_HEADERS) \
        $(N_HEADERS) $(N)/librmgui.a $(N)/libckdl.a Makefile
	$(NATIVE_CC) $(RMGUI_CFLAGS) $(RMGUI_CPPFLAGS) -std=c11 -Wall -Wextra -Werror -pedantic \
	    -I$(N)/include -isystem vendor/sokol -DGPU_WRAP_ALLOC \
	    -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc \
	    -o $@ tests/native_text.c tests/native_metrics.c $(N_LINK) -lEGL -lGL -ldl

$(N)/test-native-text-gles3: tests/native_text.c tests/gpu_harness.c \
        tests/native_fixtures.c tests/native_metrics.c $(NATIVE_METRICS_HEADERS) \
        $(N_HEADERS) $(N)/librmgui.a $(N)/libckdl.a Makefile
	$(NATIVE_CC) $(RMGUI_CFLAGS) $(RMGUI_CPPFLAGS) -std=c11 -Wall -Wextra -Werror -pedantic \
	    -I$(N)/include -isystem vendor/sokol -DGPU_WRAP_ALLOC -DSOKOL_GLES3 \
	    -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc \
	    -o $@ tests/native_text.c tests/native_metrics.c $(N_LINK) -lEGL -lGLESv2 -ldl

check-native-text: native $(N)/test-native-text $(N)/test-native-text-gles3
	env LIBGL_ALWAYS_SOFTWARE=1 $(N)/test-native-text
	env LIBGL_ALWAYS_SOFTWARE=1 $(N)/test-native-text-gles3

$(N)/test-native-gradients: tests/native_gradients.c tests/gpu_harness.c \
        tests/native_fixtures.c tests/native_metrics.c $(NATIVE_METRICS_HEADERS) \
        $(N_HEADERS) $(N)/librmgui.a $(N)/libckdl.a Makefile
	$(NATIVE_CC) $(RMGUI_CFLAGS) $(RMGUI_CPPFLAGS) -std=c11 -Wall -Wextra -Werror -pedantic \
	    -I$(N)/include -isystem vendor/sokol -DGPU_WRAP_ALLOC \
	    -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc \
	    -o $@ tests/native_gradients.c tests/native_metrics.c $(N_LINK) -lEGL -lGL -ldl

$(N)/test-native-gradients-gles3: tests/native_gradients.c tests/gpu_harness.c \
        tests/native_fixtures.c tests/native_metrics.c $(NATIVE_METRICS_HEADERS) \
        $(N_HEADERS) $(N)/librmgui.a $(N)/libckdl.a Makefile
	$(NATIVE_CC) $(RMGUI_CFLAGS) $(RMGUI_CPPFLAGS) -std=c11 -Wall -Wextra -Werror -pedantic \
	    -I$(N)/include -isystem vendor/sokol -DGPU_WRAP_ALLOC -DSOKOL_GLES3 \
	    -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc \
	    -o $@ tests/native_gradients.c tests/native_metrics.c $(N_LINK) -lEGL -lGLESv2 -ldl

check-native-gradients: native $(N)/test-native-gradients $(N)/test-native-gradients-gles3
	env LIBGL_ALWAYS_SOFTWARE=1 $(N)/test-native-gradients
	env LIBGL_ALWAYS_SOFTWARE=1 $(N)/test-native-gradients-gles3

.PHONY: check-native-gradients

$(N)/test-native-images: tests/native_images.c tests/gpu_harness.c tests/native_fixtures.c tests/native_metrics.c $(NATIVE_METRICS_HEADERS) $(N_HEADERS) $(N)/librmgui.a $(N)/libckdl.a Makefile
	$(NATIVE_CC) $(RMGUI_CFLAGS) $(RMGUI_CPPFLAGS) -std=c11 -Wall -Wextra -Werror -pedantic -I$(N)/include -isystem vendor/sokol -DGPU_WRAP_ALLOC -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc -o $@ tests/native_images.c tests/native_metrics.c $(N_LINK) -lEGL -lGL -ldl

$(N)/test-native-images-gles3: tests/native_images.c tests/gpu_harness.c tests/native_fixtures.c tests/native_metrics.c $(NATIVE_METRICS_HEADERS) $(N_HEADERS) $(N)/librmgui.a $(N)/libckdl.a Makefile
	$(NATIVE_CC) $(RMGUI_CFLAGS) $(RMGUI_CPPFLAGS) -std=c11 -Wall -Wextra -Werror -pedantic -I$(N)/include -isystem vendor/sokol -DGPU_WRAP_ALLOC -DSOKOL_GLES3 -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc -o $@ tests/native_images.c tests/native_metrics.c $(N_LINK) -lEGL -lGLESv2 -ldl

check-native-images: native $(N)/test-native-images $(N)/test-native-images-gles3
	env LIBGL_ALWAYS_SOFTWARE=1 $(N)/test-native-images
	env LIBGL_ALWAYS_SOFTWARE=1 $(N)/test-native-images-gles3

NATIVE_MESH_SOURCES = tests/native_mesh_interop.c tests/native_metrics.c \
    tests/gpu_showcase_mesh.c showcase/gpu/rmgui_showcase_native_mesh.c
NATIVE_MESH_HEADERS = showcase/gpu/rmgui_showcase_native_mesh.h \
    showcase/rmgui_showcase.h tests/gpu_harness.c rmgui/mesh/mesh_paint.c \
    rmgui/mesh/mesh_render.h $(NATIVE_METRICS_HEADERS)

$(N)/test-native-mesh: $(NATIVE_MESH_SOURCES) $(NATIVE_MESH_HEADERS) $(N_HEADERS) $(N)/librmgui.a $(N)/libckdl.a Makefile
	$(NATIVE_CC) $(RMGUI_CFLAGS) $(RMGUI_CPPFLAGS) -std=c11 -Wall -Wextra -Werror -pedantic \
	    -I$(N)/include -isystem vendor/sokol \
	    -Wl,--wrap=rmgui_mesh_large_paint,--wrap=rmgui_mesh_paint,--wrap=rmgui_mesh_paint_surface \
	    -o $@ $(NATIVE_MESH_SOURCES) $(N_LINK) -lEGL -lGL -ldl

$(N)/test-native-mesh-gles3: $(NATIVE_MESH_SOURCES) $(NATIVE_MESH_HEADERS) $(N_HEADERS) $(N)/librmgui.a $(N)/libckdl.a Makefile
	$(NATIVE_CC) $(RMGUI_CFLAGS) $(RMGUI_CPPFLAGS) -std=c11 -Wall -Wextra -Werror -pedantic \
	    -I$(N)/include -isystem vendor/sokol -DSOKOL_GLES3 \
	    -Wl,--wrap=rmgui_mesh_large_paint,--wrap=rmgui_mesh_paint,--wrap=rmgui_mesh_paint_surface \
	    -o $@ $(NATIVE_MESH_SOURCES) $(N_LINK) -lEGL -lGLESv2 -ldl

check-native-mesh: native $(N)/test-native-mesh $(N)/test-native-mesh-gles3 $(SHOWCASE_GLBS)
	env LIBGL_ALWAYS_SOFTWARE=1 $(N)/test-native-mesh
	env LIBGL_ALWAYS_SOFTWARE=1 $(N)/test-native-mesh-gles3

.PHONY: check-native-mesh

$(N)/test-native-geometry: tests/native_geometry.c tests/gpu_harness.c tests/native_metrics.c $(NATIVE_METRICS_HEADERS) $(N_HEADERS) $(N)/librmgui.a $(N)/libckdl.a Makefile
	$(NATIVE_CC) $(RMGUI_CFLAGS) $(RMGUI_CPPFLAGS) -std=c11 -Wall -Wextra -Werror -pedantic -I$(N)/include -isystem vendor/sokol -DGPU_WRAP_ALLOC -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc -o $@ tests/native_geometry.c tests/native_metrics.c $(N_LINK) -lEGL -lGL -ldl

$(N)/test-native-geometry-gles3: tests/native_geometry.c tests/gpu_harness.c tests/native_metrics.c $(NATIVE_METRICS_HEADERS) $(N_HEADERS) $(N)/librmgui.a $(N)/libckdl.a Makefile
	$(NATIVE_CC) $(RMGUI_CFLAGS) $(RMGUI_CPPFLAGS) -std=c11 -Wall -Wextra -Werror -pedantic -I$(N)/include -isystem vendor/sokol -DGPU_WRAP_ALLOC -DSOKOL_GLES3 -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc -o $@ tests/native_geometry.c tests/native_metrics.c $(N_LINK) -lEGL -lGLESv2 -ldl

check-native-geometry: native $(N)/test-native-geometry $(N)/test-native-geometry-gles3
	env LIBGL_ALWAYS_SOFTWARE=1 $(N)/test-native-geometry
	env LIBGL_ALWAYS_SOFTWARE=1 $(N)/test-native-geometry-gles3

$(N)/test-native-mixed: tests/native_mixed.c tests/gpu_harness.c \
        tests/native_fixtures.c tests/native_metrics.c $(NATIVE_METRICS_HEADERS) \
        $(N_HEADERS) $(N)/librmgui.a $(N)/libckdl.a Makefile
	$(NATIVE_CC) $(RMGUI_CFLAGS) $(RMGUI_CPPFLAGS) -std=c11 -Wall -Wextra -Werror -pedantic \
	    -I$(N)/include -isystem vendor/sokol -DGPU_WRAP_ALLOC \
	    -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc \
	    -o $@ tests/native_mixed.c tests/native_metrics.c $(N_LINK) -lEGL -lGL -ldl

$(N)/test-native-mixed-gles3: tests/native_mixed.c tests/gpu_harness.c \
        tests/native_fixtures.c tests/native_metrics.c $(NATIVE_METRICS_HEADERS) \
        $(N_HEADERS) $(N)/librmgui.a $(N)/libckdl.a Makefile
	$(NATIVE_CC) $(RMGUI_CFLAGS) $(RMGUI_CPPFLAGS) -std=c11 -Wall -Wextra -Werror -pedantic \
	    -I$(N)/include -isystem vendor/sokol -DGPU_WRAP_ALLOC -DSOKOL_GLES3 \
	    -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc \
	    -o $@ tests/native_mixed.c tests/native_metrics.c $(N_LINK) -lEGL -lGLESv2 -ldl

check-native-mixed: native $(RMGUI_TEST_FONT) $(N)/test-native-mixed $(N)/test-native-mixed-gles3
	env LIBGL_ALWAYS_SOFTWARE=1 $(N)/test-native-mixed
	env LIBGL_ALWAYS_SOFTWARE=1 $(N)/test-native-mixed-gles3
$(N)/test-native-blur-cpu: tests/native_blur_cpu.c $(N_HEADERS) $(N)/librmgui.a $(N)/libckdl.a Makefile
	$(NATIVE_CC) $(RMGUI_CFLAGS) $(RMGUI_CPPFLAGS) -I$(N)/include -o $@ tests/native_blur_cpu.c $(N_LINK)

$(N)/test-native-effects: tests/native_effects.c tests/gpu_harness.c tests/native_fixtures.c tests/native_metrics.c tests/native_controls.c $(NATIVE_METRICS_HEADERS) $(N_HEADERS) $(N)/librmgui.a $(N)/libckdl.a Makefile
	$(NATIVE_CC) $(RMGUI_CFLAGS) $(RMGUI_CPPFLAGS) -I$(N)/include -isystem vendor/sokol -DGPU_WRAP_ALLOC -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc -o $@ tests/native_effects.c tests/native_metrics.c tests/native_controls.c $(N_LINK) -lEGL -lGL -ldl

$(N)/test-native-effects-gles3: tests/native_effects.c tests/gpu_harness.c tests/native_fixtures.c tests/native_metrics.c tests/native_controls.c $(NATIVE_METRICS_HEADERS) $(N_HEADERS) $(N)/librmgui.a $(N)/libckdl.a Makefile
	$(NATIVE_CC) $(RMGUI_CFLAGS) $(RMGUI_CPPFLAGS) -I$(N)/include -isystem vendor/sokol -DGPU_WRAP_ALLOC -DSOKOL_GLES3 -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc -o $@ tests/native_effects.c tests/native_metrics.c tests/native_controls.c $(N_LINK) -lEGL -lGLESv2 -ldl

$(N)/test-native-effect-fields: tests/native_effect_fields.c tests/gpu_harness.c tests/native_fixtures.c tests/native_metrics.c $(NATIVE_METRICS_HEADERS) $(N_HEADERS) $(N)/librmgui.a $(N)/libckdl.a Makefile
	$(NATIVE_CC) $(RMGUI_CFLAGS) $(RMGUI_CPPFLAGS) -I$(N)/include -isystem vendor/sokol -DGPU_WRAP_ALLOC -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc -o $@ tests/native_effect_fields.c tests/native_metrics.c $(N_LINK) -lEGL -lGL -ldl

$(N)/test-native-effect-fields-gles3: tests/native_effect_fields.c tests/gpu_harness.c tests/native_fixtures.c tests/native_metrics.c $(NATIVE_METRICS_HEADERS) $(N_HEADERS) $(N)/librmgui.a $(N)/libckdl.a Makefile
	$(NATIVE_CC) $(RMGUI_CFLAGS) $(RMGUI_CPPFLAGS) -I$(N)/include -isystem vendor/sokol -DGPU_WRAP_ALLOC -DSOKOL_GLES3 -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc -o $@ tests/native_effect_fields.c tests/native_metrics.c $(N_LINK) -lEGL -lGLESv2 -ldl

check-native-effects: native $(N)/test-native-blur-cpu $(N)/test-native-effects $(N)/test-native-effects-gles3 $(N)/test-native-effect-fields $(N)/test-native-effect-fields-gles3
	$(N)/test-native-blur-cpu
	env LIBGL_ALWAYS_SOFTWARE=1 $(N)/test-native-effects
	env LIBGL_ALWAYS_SOFTWARE=1 $(N)/test-native-effects-gles3
	env LIBGL_ALWAYS_SOFTWARE=1 $(N)/test-native-effect-fields
	env LIBGL_ALWAYS_SOFTWARE=1 $(N)/test-native-effect-fields-gles3

else
check-native-skeleton:
	@echo 'check-native-skeleton requires RMGUI_NATIVE_GPU=1' >&2; exit 1
check-native-frame:
	@echo 'check-native-frame requires RMGUI_NATIVE_GPU=1' >&2; exit 1
check-native-text:
	@echo 'check-native-text requires RMGUI_NATIVE_GPU=1' >&2; exit 1
check-native-geometry:
	@echo 'check-native-geometry requires RMGUI_NATIVE_GPU=1' >&2; exit 1
check-native-mixed:
	@echo 'check-native-mixed requires RMGUI_NATIVE_GPU=1' >&2; exit 1
check-native-effects:
	@echo 'check-native-effects requires RMGUI_NATIVE_GPU=1' >&2; exit 1
endif

.PHONY: check-native-skeleton check-native-frame check-native-geometry check-native-text check-native-images
.PHONY: check-native-mixed
.PHONY: check-native-effects
check-native-d3d11:
	sh tests/native_backends.sh d3d11 '$(WINDOWS_CC)'

check-native-metal:
	sh tests/native_backends.sh metal '$(MACOS_CC)'

check-native-backends: check-native-d3d11 check-native-metal

.PHONY: check-native-backends check-native-d3d11 check-native-metal


# ------------------------------------------------------ Native GPU benchmark
# CPU raster + upload versus native GPU on the EGL surfaceless GLES3 device.

$(N)/test-gpu-bench: tests/gpu_bench.c tests/target_record_painters.c \
                     $(N_RECORD_SHOWCASE_OBJS) \
                     tests/native_bench_trace.c tests/native_bench_trace.h \
                     tests/native_metrics.c tests/native_metrics.h tests/native_tolerances.h \
                     tests/gpu_showcase_mesh.c showcase/gpu/rmgui_showcase_native_mesh.c \
                     showcase/gpu/rmgui_showcase_native_mesh.h \
                     showcase/gpu/rmgui_showcase_native.c showcase/gpu/rmgui_showcase_native.h \
                     $(N)/librmgui.a $(N)/libckdl.a Makefile
	$(NATIVE_CC) $(RMGUI_CFLAGS) -DSOKOL_GLES3 -Ishowcase -I$(N)/include \
	    $(RMGUI_CPPFLAGS) -isystem vendor/sokol $< tests/native_bench_trace.c \
	    tests/native_metrics.c tests/gpu_showcase_mesh.c \
	    showcase/gpu/rmgui_showcase_native_mesh.c showcase/gpu/rmgui_showcase_native.c \
	    $(N_RECORD_SHOWCASE_OBJS) \
	    $(RECORD_WRAP) $(N_LINK) -lEGL -lGLESv2 -o $@

$(N)/test-gpu-attribution: tests/gpu_attribution.c tests/gpu_bench.c tests/target_record_painters.c \
        $(N_RECORD_SHOWCASE_OBJS) tests/native_bench_trace.c tests/native_bench_trace.h \
        tests/native_metrics.c tests/native_metrics.h tests/native_tolerances.h \
        tests/gpu_showcase_mesh.c rmgui/mesh/mesh_paint.c \
        showcase/gpu/rmgui_showcase_native_mesh.c showcase/gpu/rmgui_showcase_native_mesh.h \
        showcase/gpu/rmgui_showcase_native.c showcase/gpu/rmgui_showcase_native.h \
        $(N)/librmgui.a $(N)/libckdl.a Makefile
	$(NATIVE_CC) $(RMGUI_CFLAGS) -DSOKOL_GLES3 -Ishowcase -I$(N)/include \
	    $(RMGUI_CPPFLAGS) -isystem vendor/sokol $< tests/native_bench_trace.c \
	    tests/native_metrics.c tests/gpu_showcase_mesh.c \
	    showcase/gpu/rmgui_showcase_native_mesh.c showcase/gpu/rmgui_showcase_native.c \
	    $(N_RECORD_SHOWCASE_OBJS) $(RECORD_WRAP) -Wl,--wrap=main \
	    -Wl,--wrap=rmgui__native_field_program_draw \
	    -Wl,--wrap=rmgui__native_text_encode,--wrap=rmgui__native_blur_encode \
	    -Wl,--wrap=rmgui__native_image_encode,--wrap=rmgui__native_gradient_encode,--wrap=rmgui__native_effects_encode \
	    -Wl,--wrap=glDrawArrays,--wrap=glDrawElements \
	    -Wl,--wrap=glDrawArraysInstanced,--wrap=glDrawElementsInstanced \
	    -Wl,--wrap=glDrawElementsBaseVertex,--wrap=glDrawElementsInstancedBaseVertex \
	    $(N_LINK) -lEGL -lGLESv2 -o $@

check-gpu-bench: $(RMGUI_TEST_FONT) $(SHOWCASE_GLBS) $(N)/test-gpu-bench
	sh tests/gpu_bench.sh '$(N)/test-gpu-bench'

.PHONY: check-gpu-bench

$(N)/test-gui-compare-stats: tests/gui_compare_stats_test.c \
        tests/gui_compare_stats.c tests/gui_compare_stats.h Makefile
	@mkdir -p $(@D)
	$(NATIVE_CC) $(RMGUI_CFLAGS) $< -o $@

check-gui-compare-stats: $(N)/test-gui-compare-stats
	$(N)/test-gui-compare-stats

.PHONY: check-gui-compare-stats

$(N)/test-gui-compare-fixture: tests/gui_compare_fixture.c \
        tests/gui_compare_fixture_test.c tests/gui_compare_fixture.h \
        tests/gui_compare_stats.h Makefile
	@mkdir -p $(@D)
	$(NATIVE_CC) $(RMGUI_CFLAGS) tests/gui_compare_fixture.c \
	    tests/gui_compare_fixture_test.c -lm -o $@

check-gui-compare-fixture: $(N)/test-gui-compare-fixture
	$(N)/test-gui-compare-fixture

.PHONY: check-gui-compare-fixture

$(N)/test-gui-compare-fence: tests/gui_compare_fence_test.c \
        tests/gui_compare_fence.c tests/gui_compare_fence.h Makefile
	@mkdir -p $(@D)
	$(NATIVE_CC) $(RMGUI_CFLAGS) -pthread $< -lEGL -lGLESv2 -o $@

check-gui-compare-fence: $(N)/test-gui-compare-fence
	$(N)/test-gui-compare-fence

.PHONY: check-gui-compare-fence

$(N)/test-gui-compare-lifecycle: tests/gui_compare_lifecycle_test.c \
        tests/gui_compare_lifecycle.c tests/gui_compare_lifecycle.h \
        tests/gui_compare_fixture.c tests/gui_compare_fixture.h \
        tests/gui_compare_stats.h Makefile
	@mkdir -p $(@D)
	$(NATIVE_CC) $(RMGUI_CFLAGS) tests/gui_compare_fixture.c \
	    tests/gui_compare_lifecycle.c $< -lm -o $@

check-gui-compare-lifecycle: $(N)/test-gui-compare-lifecycle
	$(N)/test-gui-compare-lifecycle

.PHONY: check-gui-compare-lifecycle

$(N)/test-gui-compare-accounting: tests/gui_compare_accounting_test.c \
        tests/gui_compare_accounting.c tests/gui_compare_accounting.h Makefile
	@mkdir -p $(@D)
	$(NATIVE_CC) $(RMGUI_CFLAGS) -Wconversion -Wstrict-prototypes -pthread $< -o $@

check-gui-compare-accounting: $(N)/test-gui-compare-accounting
	$(N)/test-gui-compare-accounting

.PHONY: check-gui-compare-accounting

$(N)/test-gui-compare-tick: tests/gui_compare_tick_test.c \
        tests/gui_compare_tick.c tests/gui_compare_tick.h \
        tests/gui_compare_fixture.c tests/gui_compare_fixture.h \
        tests/gui_compare_stats.h Makefile
	@mkdir -p $(@D)
	$(NATIVE_CC) $(RMGUI_CFLAGS) -Wconversion -Wstrict-prototypes -pthread \
	    tests/gui_compare_tick_test.c tests/gui_compare_fixture.c -lm -o $@

check-gui-compare-tick: $(N)/test-gui-compare-tick
	timeout 100s $(N)/test-gui-compare-tick

.PHONY: check-gui-compare-tick

$(N)/test-gui-compare-record: tests/gui_compare_record_test.c \
        tests/gui_compare_record.c tests/gui_compare_record.h Makefile
	@mkdir -p $(@D)
	$(NATIVE_CC) $(RMGUI_CFLAGS) -Wconversion -Wstrict-prototypes \
	    tests/gui_compare_record.c tests/gui_compare_record_test.c -o $@

check-gui-compare-record: $(N)/test-gui-compare-record
	timeout 30s $(N)/test-gui-compare-record

.PHONY: check-gui-compare-record

$(N)/test-gui-compare-reconcile: tests/gui_compare_reconcile_test.c \
        tests/gui_compare_reconcile.c tests/gui_compare_reconcile.h \
        tests/gui_compare_record.c tests/gui_compare_record.h \
        tests/gui_compare_lifecycle.c tests/gui_compare_lifecycle.h \
        tests/gui_compare_fixture.c tests/gui_compare_fixture.h \
        tests/gui_compare_stats.h Makefile
	@mkdir -p $(@D)
	$(NATIVE_CC) $(RMGUI_CFLAGS) -Wconversion -Wstrict-prototypes \
	    tests/gui_compare_reconcile_test.c tests/gui_compare_reconcile.c \
	    tests/gui_compare_record.c tests/gui_compare_lifecycle.c \
	    tests/gui_compare_fixture.c -lm -o $@

check-gui-compare-reconcile: $(N)/test-gui-compare-reconcile
	timeout 90s $(N)/test-gui-compare-reconcile

.PHONY: check-gui-compare-reconcile


# -------------------------------------------------------- Volumetric orb

$(N)/test-gpu-cloud-orb: tests/gpu_cloud_orb.c $(N_HEADERS) \
                         $(N)/librmgui.a $(N)/libckdl.a Makefile
	$(NATIVE_CC) $(RMGUI_CFLAGS) -I$(N)/include -isystem vendor/sokol \
	    -o $@ tests/gpu_cloud_orb.c $(N_LINK) -lEGL -lGL

$(N)/test-gpu-cloud-orb-gles3: tests/gpu_cloud_orb.c $(N_HEADERS) \
                               $(N)/librmgui.a $(N)/libckdl.a Makefile
	$(NATIVE_CC) $(RMGUI_CFLAGS) -DSOKOL_GLES3 -I$(N)/include \
	    -isystem vendor/sokol -o $@ tests/gpu_cloud_orb.c $(N_LINK) -lEGL -lGLESv2

check-gpu-cloud-orb: native $(N)/test-gpu-cloud-orb check-gpu-sokol-shaders
	sh tests/gpu_cloud_orb.sh $(N)/test-gpu-cloud-orb

check-gpu-cloud-orb-gles3: native $(N)/test-gpu-cloud-orb-gles3 check-gpu-sokol-shaders
	sh tests/gpu_cloud_orb.sh $(N)/test-gpu-cloud-orb-gles3

check-gpu-cloud-orb-webgl2: wasm check-gpu-sokol-shaders
	sh tests/gpu_cloud_orb.sh --webgl2 '$(WASM_CC)' '$(CHROMIUM)'

.PHONY: check-gpu-cloud-orb check-gpu-cloud-orb-gles3 check-gpu-cloud-orb-webgl2

check-native-showcase: showcase-web-gate check-tray-icons
	sh tests/native_showcase.sh build/showcase-web-gate '$(CHROMIUM)' '$(NODE)'

.PHONY: check-native-showcase


# native-shader330: offline source-array bridge; independent of package builds.
build/tools/native-shader330: tools/native_shader330.c
	mkdir -p $(@D)
	$(NATIVE_CC) -std=c11 -Wall -Wextra -Werror -pedantic -O2 -o $@ $<

native-shader330: build/tools/native-shader330

check-native-shader330: native-shader330
	sh tests/native_shader330.sh build/tools/native-shader330 '$(NATIVE_CC)'

.PHONY: native-shader330 check-native-shader330
