# Makefile — the RMGui static library for three targets, and its checks.
#
#   make native         build/native/   with cc and ar
#   make wasm           build/wasm/     with emcc and emar; setjmp/longjmp
#                                       lowered through JS invoke_* stubs
#   make wasm-eh        build/wasm-eh/  with emcc and emar and
#                                       RMGUI_WASM_EH_CFLAGS: setjmp/longjmp
#                                       lowered to wasm exception handling,
#                                       for JSPI hosts
#   make check-native   the native package, all through the consumer contract
#   make check-wasm     check-native, then the harness built with emcc from
#                       build/wasm and run under node, byte for byte against
#                       the native run
#   make check-wasm-eh  the same for build/wasm-eh
#   make clean
#
# Each target directory is a package: librmgui.a, libckdl.a,
# include/rmgui/*.h (public headers only), licenses/ (the notices of all code
# in the archives) and rmgui.target (label: version, ABI, toolchain, flags).
#
# The consumer contract: compile as C11 with -I<target>/include, include
# <rmgui/rmgui.h> or any single public header, and link
# `librmgui.a libckdl.a -lm` after the consumer's own objects, adding the
# consumer_link_flags rmgui.target names (wasm-eh: RMGUI_WASM_EH_LDFLAGS).
# Every test below is such a consumer. GNU make; no other build tool.

include rmgui.mk

NATIVE_CC = cc
NATIVE_AR = ar
NATIVE_NM = nm
WASM_CC = emcc
WASM_AR = emar
WASM_NM = emnm
NODE = node
# The library is bytes-in and ships no font; the painter checks need one.
# The default is the repository's own test face, never packaged: mononoki
# Regular, Version 1.006 (its name table), Copyright (c) 2022 Matthias
# Tellen, SIL Open Font License 1.1 (assets/fonts/OFL.txt). Both files are
# byte copies of mindfather/automugen client/assets/fonts/ as added in
# commit d5316ce0d703df5101aa18b98e313e8a7e7aad45.
RMGUI_TEST_FONT = assets/fonts/mononoki-Regular.ttf

N = build/native
W = build/wasm
E = build/wasm-eh

PACKAGE_INPUTS = rmgui/rmgui.h LICENSE vendor/ckdl/COPYING \
                 vendor/stb/stb_truetype.h tools/stage-meta.sh rmgui.mk

N_LIB_OBJS = $(RMGUI_SRCS:%.c=$(N)/obj/%.o)
N_CKDL_OBJS = $(CKDL_SRCS:%.c=$(N)/obj/%.o)
N_HEADERS = $(RMGUI_PUBLIC_HEADERS:%=$(N)/include/%)
N_LINK = $(N)/librmgui.a $(N)/libckdl.a $(RMGUI_LDLIBS)

W_LIB_OBJS = $(RMGUI_SRCS:%.c=$(W)/obj/%.o)
W_CKDL_OBJS = $(CKDL_SRCS:%.c=$(W)/obj/%.o)
W_HEADERS = $(RMGUI_PUBLIC_HEADERS:%=$(W)/include/%)
W_LINK = $(W)/librmgui.a $(W)/libckdl.a $(RMGUI_LDLIBS)

E_LIB_OBJS = $(RMGUI_SRCS:%.c=$(E)/obj/%.o)
E_CKDL_OBJS = $(CKDL_SRCS:%.c=$(E)/obj/%.o)
E_HEADERS = $(RMGUI_PUBLIC_HEADERS:%=$(E)/include/%)
E_LINK = $(E)/librmgui.a $(E)/libckdl.a $(RMGUI_LDLIBS)

# NODERAWFS: the wasm harness reads the font and fixture and writes its sheet
# on the host filesystem, so parity compares the same bytes, not a loader.
WASM_TEST_LDFLAGS = -sENVIRONMENT=node -sNODERAWFS=1 -sALLOW_MEMORY_GROWTH=1

CONFORMANCE_SRCS = \
    tests/conformance/main.c tests/conformance/fixture.c \
    tests/conformance/declared.c tests/conformance/sheet.c \
    tests/conformance/checks_basic.c tests/conformance/checks_frame.c \
    tests/conformance/vocabulary.c tests/conformance/completeness.c
CONFORMANCE_FIXTURE = tests/fixtures/wysiwym-conformance/style.kdl
N_CONFORMANCE_OBJS = $(CONFORMANCE_SRCS:%.c=$(N)/%.o)
W_CONFORMANCE_OBJS = $(CONFORMANCE_SRCS:%.c=$(W)/%.o)
E_CONFORMANCE_OBJS = $(CONFORMANCE_SRCS:%.c=$(E)/%.o)

all: native

native: $(N)/librmgui.a $(N)/libckdl.a $(N_HEADERS) $(N)/rmgui.target

wasm: $(W)/librmgui.a $(W)/libckdl.a $(W_HEADERS) $(W)/rmgui.target

wasm-eh: $(E)/librmgui.a $(E)/libckdl.a $(E_HEADERS) $(E)/rmgui.target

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

$(N)/include/rmgui/%.h: rmgui/%.h
	@mkdir -p $(@D)
	cp $< $@

$(W)/include/rmgui/%.h: rmgui/%.h
	@mkdir -p $(@D)
	cp $< $@

$(E)/include/rmgui/%.h: rmgui/%.h
	@mkdir -p $(@D)
	cp $< $@

$(N)/rmgui.target: $(PACKAGE_INPUTS)
	sh tools/stage-meta.sh $(N) native '$(NATIVE_CC)' '$(RMGUI_CFLAGS)'

$(W)/rmgui.target: $(PACKAGE_INPUTS)
	sh tools/stage-meta.sh $(W) wasm '$(WASM_CC)' '$(RMGUI_CFLAGS)'

$(E)/rmgui.target: $(PACKAGE_INPUTS)
	sh tools/stage-meta.sh $(E) wasm-eh '$(WASM_CC)' \
	    '$(RMGUI_CFLAGS) $(RMGUI_WASM_EH_CFLAGS)' '$(RMGUI_WASM_EH_LDFLAGS)'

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

$(N)/test-owner: $(N)/tests/owner.o $(N)/librmgui.a $(N)/libckdl.a
	$(NATIVE_CC) -o $@ $(N)/tests/owner.o $(N_LINK)

$(N)/test-conformance: $(N_CONFORMANCE_OBJS) $(N)/librmgui.a $(N)/libckdl.a
	$(NATIVE_CC) -o $@ $(N_CONFORMANCE_OBJS) $(N_LINK)

$(W)/test-consumer.js: $(W)/tests/consumer.o $(W)/librmgui.a $(W)/libckdl.a
	$(WASM_CC) -O2 $(WASM_TEST_LDFLAGS) -o $@ $(W)/tests/consumer.o $(W_LINK)

$(W)/test-stb-provider.js: $(W)/tests/stb_provider.o $(W)/librmgui.a $(W)/libckdl.a
	$(WASM_CC) -O2 $(WASM_TEST_LDFLAGS) -o $@ $(W)/tests/stb_provider.o $(W_LINK)

$(W)/test-owner.js: $(W)/tests/owner.o $(W)/librmgui.a $(W)/libckdl.a
	$(WASM_CC) -O2 $(WASM_TEST_LDFLAGS) -o $@ $(W)/tests/owner.o $(W_LINK)

$(W)/test-conformance.js: $(W_CONFORMANCE_OBJS) $(W)/librmgui.a $(W)/libckdl.a
	$(WASM_CC) -O2 $(WASM_TEST_LDFLAGS) -o $@ $(W_CONFORMANCE_OBJS) $(W_LINK)

$(E)/test-consumer.js: $(E)/tests/consumer.o $(E)/librmgui.a $(E)/libckdl.a
	$(WASM_CC) -O2 $(RMGUI_WASM_EH_LDFLAGS) $(WASM_TEST_LDFLAGS) -o $@ \
	    $(E)/tests/consumer.o $(E_LINK)

$(E)/test-stb-provider.js: $(E)/tests/stb_provider.o $(E)/librmgui.a $(E)/libckdl.a
	$(WASM_CC) -O2 $(RMGUI_WASM_EH_LDFLAGS) $(WASM_TEST_LDFLAGS) -o $@ \
	    $(E)/tests/stb_provider.o $(E_LINK)

$(E)/test-owner.js: $(E)/tests/owner.o $(E)/librmgui.a $(E)/libckdl.a
	$(WASM_CC) -O2 $(RMGUI_WASM_EH_LDFLAGS) $(WASM_TEST_LDFLAGS) -o $@ \
	    $(E)/tests/owner.o $(E_LINK)

$(E)/test-conformance.js: $(E_CONFORMANCE_OBJS) $(E)/librmgui.a $(E)/libckdl.a
	$(WASM_CC) -O2 $(RMGUI_WASM_EH_LDFLAGS) $(WASM_TEST_LDFLAGS) -o $@ \
	    $(E_CONFORMANCE_OBJS) $(E_LINK)

check-native: native $(RMGUI_TEST_FONT) $(N)/test-consumer \
              $(N)/test-whole-archive $(N)/test-kernel $(N)/test-faces \
              $(N)/test-stb-provider $(N)/test-owner $(N)/test-conformance
	sh tests/headers.sh '$(NATIVE_CC)' '$(RMGUI_CFLAGS)' $(N)/include \
	    $(RMGUI_PUBLIC_HEADERS)
	sh tests/symbols.sh '$(NATIVE_NM)' $(N)/librmgui.a
	$(N)/test-consumer
	$(N)/test-whole-archive
	$(N)/test-kernel
	$(N)/test-faces $(RMGUI_TEST_FONT)
	$(N)/test-stb-provider $(RMGUI_TEST_FONT)
	$(N)/test-owner $(RMGUI_TEST_FONT)
	sh tests/conformance.sh $(N)/conformance $(N)/include/rmgui/ui_style.h \
	    $(RMGUI_TEST_FONT) $(CONFORMANCE_FIXTURE) $(N)/test-conformance

check-wasm: check-native wasm $(W)/test-consumer.js $(W)/test-stb-provider.js \
            $(W)/test-owner.js $(W)/test-conformance.js
	sh tests/headers.sh '$(WASM_CC)' '$(RMGUI_CFLAGS)' $(W)/include \
	    $(RMGUI_PUBLIC_HEADERS)
	sh tests/symbols.sh '$(WASM_NM)' $(W)/librmgui.a
	sh tests/longjmp.sh $(W)/test-owner.js js
	$(NODE) $(W)/test-consumer.js
	$(NODE) $(W)/test-stb-provider.js $(RMGUI_TEST_FONT)
	$(NODE) $(W)/test-owner.js $(RMGUI_TEST_FONT)
	sh tests/conformance.sh $(W)/conformance $(W)/include/rmgui/ui_style.h \
	    $(RMGUI_TEST_FONT) $(CONFORMANCE_FIXTURE) \
	    $(NODE) $(W)/test-conformance.js
	sh tests/parity.sh $(N)/conformance $(W)/conformance

check-wasm-eh: check-native wasm-eh $(E)/test-consumer.js \
               $(E)/test-stb-provider.js $(E)/test-owner.js \
               $(E)/test-conformance.js
	sh tests/headers.sh '$(WASM_CC)' '$(RMGUI_CFLAGS) $(RMGUI_WASM_EH_CFLAGS)' \
	    $(E)/include $(RMGUI_PUBLIC_HEADERS)
	sh tests/symbols.sh '$(WASM_NM)' $(E)/librmgui.a
	sh tests/longjmp.sh $(E)/test-owner.js wasm
	$(NODE) $(E)/test-consumer.js
	$(NODE) $(E)/test-stb-provider.js $(RMGUI_TEST_FONT)
	$(NODE) $(E)/test-owner.js $(RMGUI_TEST_FONT)
	sh tests/conformance.sh $(E)/conformance $(E)/include/rmgui/ui_style.h \
	    $(RMGUI_TEST_FONT) $(CONFORMANCE_FIXTURE) \
	    $(NODE) $(E)/test-conformance.js
	sh tests/parity.sh $(N)/conformance $(E)/conformance

clean:
	rm -rf build

.PHONY: all native wasm wasm-eh check-native check-wasm check-wasm-eh clean
.DELETE_ON_ERROR:

-include $(N_LIB_OBJS:.o=.d) $(N_CKDL_OBJS:.o=.d) \
         $(W_LIB_OBJS:.o=.d) $(W_CKDL_OBJS:.o=.d) \
         $(E_LIB_OBJS:.o=.d) $(E_CKDL_OBJS:.o=.d) \
         $(N_CONFORMANCE_OBJS:.o=.d) $(W_CONFORMANCE_OBJS:.o=.d) \
         $(E_CONFORMANCE_OBJS:.o=.d) \
         $(N)/tests/consumer.d $(N)/tests/kernel.d $(N)/tests/faces.d \
         $(N)/tests/stb_provider.d $(N)/tests/owner.d $(W)/tests/consumer.d \
         $(W)/tests/stb_provider.d $(W)/tests/owner.d $(E)/tests/consumer.d \
         $(E)/tests/stb_provider.d $(E)/tests/owner.d
