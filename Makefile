# Makefile — the RMGui static library for two targets, and its checks.
#
#   make native        build/native/{librmgui.a,libckdl.a,include/rmgui/*.h}
#                      with cc and ar
#   make wasm          build/wasm/{librmgui.a,libckdl.a,include/rmgui/*.h}
#                      with emcc and emar
#   make check-native  the native archive, its installed headers and the
#                      conformance harness, all through the consumer contract
#   make check-wasm    check-native, then the same harness built with emcc and
#                      run under node, byte-for-byte against the native run
#   make clean
#
# The consumer contract: compile with -I<target>/include, include
# <rmgui/rmgui.h> or any single public header, and link
# `librmgui.a libckdl.a -lm` after the consumer's own objects. Every test
# below is such a consumer: it sees the staged public headers only and links
# the archives only. GNU make; no other build tool.

include rmgui.mk

NATIVE_CC = cc
NATIVE_AR = ar
NATIVE_NM = nm
WASM_CC = emcc
WASM_AR = emar
NODE = node
# The library is bytes-in and ships no font; the painter checks need one.
RMGUI_TEST_FONT = assets/fonts/mononoki-Regular.ttf

N = build/native
W = build/wasm

N_LIB_OBJS = $(RMGUI_SRCS:%.c=$(N)/obj/%.o)
N_CKDL_OBJS = $(CKDL_SRCS:%.c=$(N)/obj/%.o)
N_HEADERS = $(RMGUI_PUBLIC_HEADERS:%=$(N)/include/%)
N_LINK = $(N)/librmgui.a $(N)/libckdl.a $(RMGUI_LDLIBS)

W_LIB_OBJS = $(RMGUI_SRCS:%.c=$(W)/obj/%.o)
W_CKDL_OBJS = $(CKDL_SRCS:%.c=$(W)/obj/%.o)
W_HEADERS = $(RMGUI_PUBLIC_HEADERS:%=$(W)/include/%)
W_LINK = $(W)/librmgui.a $(W)/libckdl.a $(RMGUI_LDLIBS)
# NODERAWFS: the wasm harness reads the font and fixture and writes its sheet
# on the host filesystem, so parity compares the same bytes, not a loader.
W_TEST_LDFLAGS = -sENVIRONMENT=node -sNODERAWFS=1 -sALLOW_MEMORY_GROWTH=1

CONFORMANCE_SRCS = \
    tests/conformance/main.c tests/conformance/fixture.c \
    tests/conformance/declared.c tests/conformance/sheet.c \
    tests/conformance/checks_basic.c tests/conformance/checks_frame.c \
    tests/conformance/vocabulary.c tests/conformance/completeness.c
CONFORMANCE_FIXTURE = tests/fixtures/wysiwym-conformance/style.kdl
N_CONFORMANCE_OBJS = $(CONFORMANCE_SRCS:%.c=$(N)/%.o)
W_CONFORMANCE_OBJS = $(CONFORMANCE_SRCS:%.c=$(W)/%.o)

all: native

native: $(N)/librmgui.a $(N)/libckdl.a $(N_HEADERS)

wasm: $(W)/librmgui.a $(W)/libckdl.a $(W_HEADERS)

# ------------------------------------------------------------- library

$(N)/obj/%.o: %.c rmgui.mk
	@mkdir -p $(@D)
	$(NATIVE_CC) $(RMGUI_CFLAGS) $(RMGUI_CPPFLAGS) -MMD -MP -c $< -o $@

$(W)/obj/%.o: %.c rmgui.mk
	@mkdir -p $(@D)
	$(WASM_CC) $(RMGUI_CFLAGS) $(RMGUI_CPPFLAGS) -MMD -MP -c $< -o $@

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

$(N)/include/rmgui/%.h: rmgui/%.h
	@mkdir -p $(@D)
	cp $< $@

$(W)/include/rmgui/%.h: rmgui/%.h
	@mkdir -p $(@D)
	cp $< $@

# --------------------------------------------------------------- tests

$(N)/tests/%.o: tests/%.c $(N_HEADERS)
	@mkdir -p $(@D)
	$(NATIVE_CC) $(RMGUI_CFLAGS) -I$(N)/include -MMD -MP -c $< -o $@

$(W)/tests/%.o: tests/%.c $(W_HEADERS)
	@mkdir -p $(@D)
	$(WASM_CC) $(RMGUI_CFLAGS) -I$(W)/include -MMD -MP -c $< -o $@

$(N)/test-consumer: $(N)/tests/consumer.o $(N)/librmgui.a $(N)/libckdl.a
	$(NATIVE_CC) -o $@ $(N)/tests/consumer.o $(N_LINK)

$(N)/test-kernel: $(N)/tests/kernel.o $(N)/librmgui.a $(N)/libckdl.a
	$(NATIVE_CC) -o $@ $(N)/tests/kernel.o $(N_LINK)

$(N)/test-faces: $(N)/tests/faces.o $(N)/librmgui.a $(N)/libckdl.a
	$(NATIVE_CC) -o $@ $(N)/tests/faces.o $(N_LINK)

$(N)/test-conformance: $(N_CONFORMANCE_OBJS) $(N)/librmgui.a $(N)/libckdl.a
	$(NATIVE_CC) -o $@ $(N_CONFORMANCE_OBJS) $(N_LINK)

$(W)/test-consumer.js: $(W)/tests/consumer.o $(W)/librmgui.a $(W)/libckdl.a
	$(WASM_CC) -O2 $(W_TEST_LDFLAGS) -o $@ $(W)/tests/consumer.o $(W_LINK)

$(W)/test-conformance.js: $(W_CONFORMANCE_OBJS) $(W)/librmgui.a $(W)/libckdl.a
	$(WASM_CC) -O2 $(W_TEST_LDFLAGS) -o $@ $(W_CONFORMANCE_OBJS) $(W_LINK)

check-native: native $(RMGUI_TEST_FONT) $(N)/test-consumer $(N)/test-kernel \
              $(N)/test-faces $(N)/test-conformance
	sh tests/headers.sh '$(NATIVE_CC)' '$(RMGUI_CFLAGS)' $(N)/include \
	    $(RMGUI_PUBLIC_HEADERS)
	sh tests/symbols.sh '$(NATIVE_NM)' $(N)/librmgui.a
	$(N)/test-consumer
	$(N)/test-kernel
	$(N)/test-faces $(RMGUI_TEST_FONT)
	sh tests/conformance.sh $(N)/conformance $(N)/include/rmgui/ui_style.h \
	    $(RMGUI_TEST_FONT) $(CONFORMANCE_FIXTURE) $(N)/test-conformance

check-wasm: check-native wasm $(W)/test-consumer.js $(W)/test-conformance.js
	sh tests/headers.sh '$(WASM_CC)' '$(RMGUI_CFLAGS)' $(W)/include \
	    $(RMGUI_PUBLIC_HEADERS)
	$(NODE) $(W)/test-consumer.js
	sh tests/conformance.sh $(W)/conformance $(W)/include/rmgui/ui_style.h \
	    $(RMGUI_TEST_FONT) $(CONFORMANCE_FIXTURE) \
	    $(NODE) $(W)/test-conformance.js
	for run in builtin fixture; do \
	    cmp $(N)/conformance/sheet-$$run.raw $(W)/conformance/sheet-$$run.raw && \
	    diff -u $(N)/conformance/receipt-$$run.logical \
	        $(W)/conformance/receipt-$$run.logical || exit 1; \
	done
	@echo 'check-wasm: wasm sheets and receipts match native byte for byte PASS'

clean:
	rm -rf build

.PHONY: all native wasm check-native check-wasm clean
.DELETE_ON_ERROR:

-include $(N_LIB_OBJS:.o=.d) $(N_CKDL_OBJS:.o=.d) \
         $(W_LIB_OBJS:.o=.d) $(W_CKDL_OBJS:.o=.d) \
         $(N_CONFORMANCE_OBJS:.o=.d) $(W_CONFORMANCE_OBJS:.o=.d) \
         $(N)/tests/consumer.d $(N)/tests/kernel.d $(N)/tests/faces.d \
         $(W)/tests/consumer.d
