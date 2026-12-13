# rmgui.mk — module selection and compiler contract for the RMGui library.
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
# or when a module has no declaration.
#
# A consumer pays only for what it calls: librmgui.a is an archive of one
# object per source, so a linker takes only the members a program refers to
# (and, with -ffunction-sections and the target's size_link_flags, only the
# functions). A source consumer may also build a subset:
#
#     make native N=build/text-only RMGUI_SELECT="base text"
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
# Each modules.d/<m>.mk owns its module's complete declaration.

RMGUI_MODULES =

RMGUI_ELEMENT_DEPS = base text render style skin ui
# Widget-free foundation for a host that supplies its own controls.
RMGUI_CORE = base motion text render path style recipe skin ui layout
export RMGUI_NATIVE_GPU ?= 1
ifneq ($(RMGUI_NATIVE_GPU),0)
ifneq ($(RMGUI_NATIVE_GPU),1)
$(error RMGUI_NATIVE_GPU must be 0 or 1)
endif
endif
RMGUI_MANIFESTS := $(sort $(wildcard modules.d/*.mk))
include $(RMGUI_MANIFESTS)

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
ifeq ($(filter gpu_native,$(RMGUI_SELECT)),)
override RMGUI_NATIVE_GPU := 0
endif

RMGUI_SRCS = $(foreach m,$(RMGUI_SELECT),$(RMGUI_MOD_$(m)_SRCS))

# Installed flat as include/rmgui/<basename>.h whatever the source directory
# (basenames are unique); consumers include <rmgui/rmgui.h> or any single
# header of a selected module.
RMGUI_PUBLIC_HEADERS = rmgui/rmgui.h \
    $(foreach m,$(RMGUI_SELECT),$(RMGUI_MOD_$(m)_HEADERS))

# Build inputs, not installed SDK headers. The skin authoring kit carries
# its shared construction rules separately as editable source.
RMGUI_PRIVATE_HEADERS = $(foreach m,$(RMGUI_SELECT),$(RMGUI_MOD_$(m)_PRIVATE))

# The KDL reader the style codec links (rmgui/core/style_kdl.c). Its headers
# are a build input only: no public rmgui header exposes a ckdl type.
CKDL_SRCS = \
    vendor/ckdl/src/bigint.c vendor/ckdl/src/compat.c \
    vendor/ckdl/src/parser.c vendor/ckdl/src/str.c \
    vendor/ckdl/src/tokenizer.c vendor/ckdl/src/utf8.c

# One compiler contract for every target and every unit, library or test.
# -ffp-contract=off keeps a*b+c two rounded operations on FMA targets (arm64),
# as on x86-64 baseline and wasm, so floating-point pixels agree across targets.
RMGUI_CFLAGS = -std=c11 -Wall -Wextra -Werror -pedantic -O2 -ffp-contract=off -ffunction-sections -fdata-sections $(RMGUI_INCLUDE_FLAGS)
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
