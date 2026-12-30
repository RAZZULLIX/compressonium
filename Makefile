# Copyright (c) 2026 LABORATORI RAZZULLIX SRL <https://laboratorirazzullix.it>
# SPDX-License-Identifier: GPL-3.0-or-later
#
# This file is part of Compressonium. It is free software: you can redistribute
# it and/or modify it under the terms of the GNU General Public License as
# published by the Free Software Foundation, either version 3 of the License,
# or (at your option) any later version. Distributed WITHOUT ANY WARRANTY;
# see LICENSE for the full terms.
CXX ?= g++
CC ?= gcc
NEIF_CXX ?= $(shell command -v clang++-17 2>/dev/null || command -v clang++ 2>/dev/null || echo $(CXX))
CXXFLAGS ?= -O3 -march=native -std=c++17 -pipe
CFLAGS ?= -O3 -march=native -std=c11 -pipe
BUILD := build
BIN := $(BUILD)/compressonium
MAXBIN := $(BUILD)/compressonium.max
NEIFBIN := $(BUILD)/compressonium.neif
RAWBIN := $(BUILD)/compressonium.neif.raw
XZLAUNCH := $(BUILD)/xzlaunch
HELPER := src/third_party/mcm084/mcm-text
HELPER_RAW := $(BUILD)/mcm-text.raw
PACK_DISPATCH := $(BUILD)/mcm084/mcm-text
LEGACYBIN := $(BUILD)/check_legacy_fixtures
WRS6BIN := $(BUILD)/check_wrs6_stack
LIBBSC := src/third_party/libbsc
LIBSAIS := $(LIBBSC)/bwt/libsais
MCM := src/third_party/mcm
FX2WRT := src/third_party/fx2wrt
SFS_DIR := src/third_party/super_fast_sort
SFS_OBJ := $(BUILD)/obj/$(SFS_DIR)/program.o

LIBBSC_CXX_SRCS := \
	$(LIBBSC)/adler32/adler32.cpp \
	$(LIBBSC)/bwt/bwt.cpp \
	$(LIBBSC)/coder/coder.cpp \
	$(LIBBSC)/coder/qlfc/qlfc.cpp \
	$(LIBBSC)/coder/qlfc/qlfc_model.cpp \
	$(LIBBSC)/filters/detectors.cpp \
	$(LIBBSC)/filters/preprocessing.cpp \
	$(LIBBSC)/libbsc/libbsc.cpp \
	$(LIBBSC)/lzp/lzp.cpp \
	$(LIBBSC)/platform/platform.cpp \
	$(LIBBSC)/st/st.cpp
LIBBSC_C_SRCS := $(LIBSAIS)/libsais.c
LIBBSC_OBJS := $(patsubst %.cpp,$(BUILD)/obj/%.o,$(LIBBSC_CXX_SRCS)) \
	$(patsubst %.c,$(BUILD)/obj/%.o,$(LIBBSC_C_SRCS))

MCM_SRCS := Archive Huffman MCM Memory Util Compressor File LZ Tests
MCM_OBJS := $(patsubst %,$(BUILD)/obj/mcm/%.o,$(MCM_SRCS)) \
	$(BUILD)/obj/mcm/WordLabelModel.o
WORDLABEL_AVX2 ?= 1
WORDLABEL_LOWBYTE ?= 1
MCM_CXXFLAGS := -O3 -march=native -std=c++11 -msse2 -DNDEBUG -D_FILE_OFFSET_BITS=64 -fpermissive -w -I$(MCM)
FX2WRT_SRCS := $(FX2WRT)/preprocessor.cpp $(FX2WRT)/dictionary.cpp
FX2WRT_OBJS := $(patsubst %.cpp,$(BUILD)/obj/%.o,$(FX2WRT_SRCS))

CPPFLAGS_LIBBSC := -I$(LIBBSC) -I$(LIBSAIS) -fopenmp -DLIBBSC_OPENMP_SUPPORT -DLIBSAIS_OPENMP
CFLAGS_LIBBSC := -I$(LIBBSC)/platform -I$(LIBSAIS) -fopenmp -DLIBSAIS_OPENMP

.PHONY: all max neif clean test test-legacy test-wrs6 test-wordlabel-cross

all: $(BIN)

release: $(BIN)
	cp $(BIN) $(BUILD)/compressonium.release
	strip -s $(BUILD)/compressonium.release
	@if command -v upx >/dev/null 2>&1; then upx --best -q $(BUILD)/compressonium.release >/dev/null; else echo "upx not found; leaving $@ uncompressed"; fi

max: $(MAXBIN)

neif: $(NEIFBIN) $(PACK_DISPATCH)

NEIF_FLAGS := -O2 -march=native -ffp-contract=off -fno-exceptions -fno-rtti -fno-math-errno -fno-builtin -std=c++17 -w -I src -I src/third_party/cmixneif -I src/third_party/cmixneif/readalike_prepr -I src/third_party/cmixneif/preprocess

$(RAWBIN): src/compressonium_neif.cpp src/preproc_transforms.hpp src/mcm084_par.hpp src/mcm_comm.hpp src/wrt_preproc.hpp src/wrt_candc.hpp src/repo_paths.hpp src/third_party/cmixneif/preprocess/dict_derive.cpp src/third_party/cmixneif/detmath.cpp $(SFS_OBJ) $(FX2WRT_OBJS) | $(BUILD)
	$(NEIF_CXX) $(NEIF_FLAGS) -c src/compressonium_neif.cpp -o $(BUILD)/neif_wrap.o
	$(NEIF_CXX) $(NEIF_FLAGS) -c src/third_party/cmixneif/preprocess/dict_derive.cpp -o $(BUILD)/neif_dictderive.o
	$(NEIF_CXX) -O2 -march=native -ffp-contract=off -fno-math-errno -fno-builtin -std=c++17 -w -c src/third_party/cmixneif/detmath.cpp -o $(BUILD)/neif_detmath.o
	$(NEIF_CXX) -o $@ $(BUILD)/neif_wrap.o $(BUILD)/neif_dictderive.o $(BUILD)/neif_detmath.o $(SFS_OBJ) $(FX2WRT_OBJS) -lpthread -lz

$(XZLAUNCH): scripts/asset_pack/xzlaunch.c | $(BUILD)
	gcc -Os -s -fno-asynchronous-unwind-tables -fno-stack-protector -fno-ident -Wl,--build-id=none -Wl,--gc-sections -o $@ $< -llzma

$(HELPER_RAW): $(HELPER) | $(BUILD)
	@if command -v upx >/dev/null 2>&1 && upx -t $(HELPER) >/dev/null 2>&1; then upx -d -q -o $@ $(HELPER) >/dev/null; else cp -a $(HELPER) $@; fi

$(NEIFBIN): $(RAWBIN) $(HELPER_RAW) $(XZLAUNCH) scripts/asset_pack/pack_dual.sh | $(BUILD)
	@cp -a $(RAWBIN) $(BUILD)/neif_wrapper.stripped
	@strip -s $(BUILD)/neif_wrapper.stripped
	@bash scripts/asset_pack/pack_dual.sh $(XZLAUNCH) $(BUILD)/neif_wrapper.stripped $(HELPER_RAW) $@ >/dev/null

$(PACK_DISPATCH): scripts/asset_pack/mcm-text.dispatch.sh | $(BUILD)
	@mkdir -p $(BUILD)/mcm084
	@cp scripts/asset_pack/mcm-text.dispatch.sh $@
	@chmod +x $@

$(MAXBIN): src/compressonium_max.cpp src/identity_fields_filter.hpp src/wiki_echo_ref.hpp src/mcm084_par.hpp src/repo_paths.hpp | $(BUILD)
	$(CXX) -O2 -std=c++17 -s src/compressonium_max.cpp -o $@ -lpthread
	@if command -v upx >/dev/null 2>&1; then upx --best -q $@ >/dev/null; else echo "upx not found; leaving $@ uncompressed"; fi

$(BIN): src/compressonium.cpp src/bwt_codec.hpp src/filters.hpp src/libbsc_backend.hpp src/range_codec.hpp src/lzp_filter.hpp src/dedup_filter.hpp src/word_transform.hpp src/ppmd_codec.hpp src/ctxmix_codec.hpp src/logmix_codec.hpp src/mtf_rle_filter.hpp src/mcm_backend.hpp src/wiki_title_echo.hpp src/wiki_link_echo.hpp src/wiki_word_echo.hpp src/numeric_url_filter.hpp src/census_filter.hpp src/identity_fields_filter.hpp src/wiki_echo_ref.hpp src/mcm084_par.hpp src/repo_paths.hpp src/third_party/census/readalike_prepr/census_transform.h src/third_party/census/readalike_prepr/page_stream.h src/wrt_preproc.hpp src/header_tokenize.hpp src/third_party/fx2wrt/vocab_frozen.h src/third_party/fx2wrt/isbn_check.h src/third_party/fx2wrt/attributes.h $(FX2WRT_OBJS) $(LIBBSC_OBJS) $(MCM_OBJS) | $(BUILD)
	$(CXX) $(CXXFLAGS) $(CPPFLAGS_LIBBSC) -fopenmp src/compressonium.cpp $(FX2WRT_OBJS) $(LIBBSC_OBJS) $(MCM_OBJS) -o $@ -lpthread -fopenmp -lz

$(SFS_OBJ): $(SFS_DIR)/program.c | $(BUILD)
	@mkdir -p $(dir $@)
	$(CC) -O3 -march=native -std=c11 -w -c $< -o $@

$(BUILD)/obj/%.o: %.cpp | $(BUILD)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(CPPFLAGS_LIBBSC) -c $< -o $@

$(BUILD)/obj/%.o: %.c | $(BUILD)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(CFLAGS_LIBBSC) -c $< -o $@

$(BUILD)/obj/mcm/%.o: $(MCM)/%.cpp | $(BUILD)
	@mkdir -p $(dir $@)
	$(CXX) $(MCM_CXXFLAGS) -c $< -o $@

# word_label: strict-FP translation unit (same policy as upstream cmix-neif).
# WORDLABEL_AVX2/WORDLABEL_LOWBYTE mirror build.sh env toggles; all four
# combinations use the same fixed Forward reduction order and identical
# profile5 archives (tests/check_wordlabel_cross.sh).
$(BUILD)/obj/mcm/WordLabelModel.o: $(MCM)/WordLabelModel.cpp $(MCM)/WordLabelModel.h | $(BUILD)
	@mkdir -p $(dir $@)
	$(CXX) -O3 -march=native -std=gnu++11 -msse2 -DNDEBUG -D_FILE_OFFSET_BITS=64 -fpermissive -w -I$(MCM) \
		-ffp-contract=off -fno-math-errno -fno-builtin \
		-DWL_AVX2=$(WORDLABEL_AVX2) -DWL_LOWBYTE=$(WORDLABEL_LOWBYTE) \
		-c $< -o $@

$(BUILD)/obj/mcm/MCM.o: $(MCM)/MCM.cpp | $(BUILD)
	@mkdir -p $(dir $@)
	$(CXX) $(MCM_CXXFLAGS) -Dmain=mcm_main -c $< -o $@

$(BUILD):
	mkdir -p $(BUILD)

clean:
	rm -rf $(BUILD)

$(LEGACYBIN): tests/check_legacy_fixtures.cpp tests/legacy_fixtures.hpp src/mcm_comm.hpp src/mcm084_par.hpp src/wrt_preproc.hpp src/repo_paths.hpp $(FX2WRT_OBJS) | $(BUILD)
	$(CXX) $(CXXFLAGS) -Isrc -I$(FX2WRT) tests/check_legacy_fixtures.cpp $(FX2WRT_OBJS) -o $@ -lpthread -lz

test-legacy: $(LEGACYBIN)
	@test -x src/third_party/mcm084/mcm-text || (echo "build src/third_party/mcm084/mcm-text first (bash src/third_party/mcm084/build.sh)"; exit 1)
	@COMPRESSONIUM_MCM084=$$(realpath src/third_party/mcm084/mcm-text) $(LEGACYBIN)

$(WRS6BIN): tests/check_wrs6_stack.cpp src/mcm_comm.hpp src/mcm084_par.hpp src/wrt_preproc.hpp src/repo_paths.hpp src/third_party/fx2wrt/vocab_frozen.h $(FX2WRT_OBJS) | $(BUILD)
	$(CXX) $(CXXFLAGS) -Isrc -I$(FX2WRT) tests/check_wrs6_stack.cpp $(FX2WRT_OBJS) -o $@ -lpthread -lz

test-wrs6: $(WRS6BIN)
	@test -x src/third_party/mcm084/mcm-text || (echo "build src/third_party/mcm084/mcm-text first (bash src/third_party/mcm084/build.sh)"; exit 1)
	@test -f src/third_party/fx2wrt/english.dic.mcm -o -n "$$COMPRESSONIUM_FX2_DICT" || (echo "english.dic.mcm asset missing"; exit 1)
	@COMPRESSONIUM_MCM084=$$(realpath src/third_party/mcm084/mcm-text) $(WRS6BIN)

test-wordlabel-cross:
	@bash tests/check_wordlabel_cross.sh

test: $(BIN)
	@echo "Round-trip smoke test on generated 256KiB text sample:"
	@mkdir -p $(BUILD)
	@yes 'The quick brown fox jumps over the lazy dog. Compressonium portability smoke test.' | head -c 262144 > $(BUILD)/smoke.in
	@$(BIN) c $(BUILD)/smoke.in $(BUILD)/smoke.cmp
	@$(BIN) d $(BUILD)/smoke.cmp $(BUILD)/smoke.out
	@cmp $(BUILD)/smoke.in $(BUILD)/smoke.out
	@$(BIN) c --splits 4 $(BUILD)/smoke.in $(BUILD)/smoke_s4.cmp
	@test "$$(head -c 4 $(BUILD)/smoke_s4.cmp)" = "CMP4"
	@$(BIN) d $(BUILD)/smoke_s4.cmp $(BUILD)/smoke_s4.out
	@cmp $(BUILD)/smoke.in $(BUILD)/smoke_s4.out
	@$(BIN) --help >/dev/null
	@echo "smoke OK (including built-in fast splits)"
