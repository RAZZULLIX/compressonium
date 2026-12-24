CXX ?= g++
CC ?= gcc
CXXFLAGS ?= -O3 -march=native -std=c++17 -pipe
CFLAGS ?= -O3 -march=native -std=c11 -pipe
BUILD := build
BIN := $(BUILD)/compressonium
MAXBIN := $(BUILD)/compressonium.max
NEIFBIN := $(BUILD)/compressonium.neif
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
MCM_OBJS := $(patsubst %,$(BUILD)/obj/mcm/%.o,$(MCM_SRCS))
MCM_CXXFLAGS := -O3 -march=native -std=c++11 -msse2 -DNDEBUG -D_FILE_OFFSET_BITS=64 -fpermissive -w -I$(MCM)
FX2WRT_SRCS := $(FX2WRT)/preprocessor.cpp $(FX2WRT)/dictionary.cpp
FX2WRT_OBJS := $(patsubst %.cpp,$(BUILD)/obj/%.o,$(FX2WRT_SRCS))

CPPFLAGS_LIBBSC := -I$(LIBBSC) -I$(LIBSAIS) -fopenmp -DLIBBSC_OPENMP_SUPPORT -DLIBSAIS_OPENMP
CFLAGS_LIBBSC := -I$(LIBBSC)/platform -I$(LIBSAIS) -fopenmp -DLIBSAIS_OPENMP

.PHONY: all max neif clean test

all: $(BIN)

release: $(BIN)
	cp $(BIN) $(BUILD)/compressonium.release
	strip -s $(BUILD)/compressonium.release
	upx --best -q $(BUILD)/compressonium.release >/dev/null

max: $(MAXBIN)

neif: $(NEIFBIN)

NEIF_FLAGS := -Oz -march=x86-64-v3 -mtune=znver2 -ffp-model=fast -mrecip=none -fno-exceptions -fno-rtti -fno-math-errno -fno-builtin -std=c++17 -w -I src -I src/third_party/cmixneif -I src/third_party/cmixneif/readalike_prepr -I src/third_party/cmixneif/preprocess

$(NEIFBIN): src/compressonium_neif.cpp src/mcm084_par.hpp src/third_party/cmixneif/preprocess/dict_derive.cpp src/third_party/cmixneif/detmath.cpp $(SFS_OBJ) | $(BUILD)
	clang++-17 $(NEIF_FLAGS) -c src/compressonium_neif.cpp -o $(BUILD)/neif_wrap.o
	clang++-17 $(NEIF_FLAGS) -c src/third_party/cmixneif/preprocess/dict_derive.cpp -o $(BUILD)/neif_dictderive.o
	clang++-17 -O2 -march=x86-64-v3 -mtune=znver2 -ffp-model=precise -ffp-contract=off -fno-math-errno -fno-builtin -std=c++17 -w -c src/third_party/cmixneif/detmath.cpp -o $(BUILD)/neif_detmath.o
	clang++-17 -fuse-ld=lld-17 -o $@ $(BUILD)/neif_wrap.o $(BUILD)/neif_dictderive.o $(BUILD)/neif_detmath.o $(SFS_OBJ)
	upx --best -q $@ >/dev/null

$(MAXBIN): src/compressonium_max.cpp src/identity_fields_filter.hpp src/wiki_echo_ref.hpp src/mcm084_par.hpp | $(BUILD)
	$(CXX) -O2 -std=c++17 -s src/compressonium_max.cpp -o $@
	upx --best -q $@ >/dev/null

$(BIN): src/compressonium.cpp src/bwt_codec.hpp src/filters.hpp src/libbsc_backend.hpp src/range_codec.hpp src/lzp_filter.hpp src/dedup_filter.hpp src/word_transform.hpp src/ppmd_codec.hpp src/ctxmix_codec.hpp src/logmix_codec.hpp src/mtf_rle_filter.hpp src/mcm_backend.hpp src/wiki_title_echo.hpp src/wiki_link_echo.hpp src/numeric_url_filter.hpp src/census_filter.hpp src/identity_fields_filter.hpp src/wiki_echo_ref.hpp src/mcm084_par.hpp src/third_party/census/readalike_prepr/census_transform.h src/third_party/census/readalike_prepr/page_stream.h src/wrt_preproc.hpp src/third_party/fx2wrt/vocab_frozen.h src/third_party/fx2wrt/isbn_check.h src/third_party/fx2wrt/attributes.h $(FX2WRT_OBJS) $(LIBBSC_OBJS) $(MCM_OBJS) | $(BUILD)
	$(CXX) $(CXXFLAGS) $(CPPFLAGS_LIBBSC) -fopenmp src/compressonium.cpp $(FX2WRT_OBJS) $(LIBBSC_OBJS) $(MCM_OBJS) -o $@ -lpthread -fopenmp

$(SFS_OBJ): $(SFS_DIR)/program.c | $(BUILD)
	@mkdir -p $(dir $@)
	$(CC) -O3 -march=x86-64-v3 -std=c11 -w -c $< -o $@

$(BUILD)/obj/%.o: %.cpp | $(BUILD)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(CPPFLAGS_LIBBSC) -c $< -o $@

$(BUILD)/obj/%.o: %.c | $(BUILD)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(CFLAGS_LIBBSC) -c $< -o $@

$(BUILD)/obj/mcm/%.o: $(MCM)/%.cpp | $(BUILD)
	@mkdir -p $(dir $@)
	$(CXX) $(MCM_CXXFLAGS) -c $< -o $@

$(BUILD)/obj/mcm/MCM.o: $(MCM)/MCM.cpp | $(BUILD)
	@mkdir -p $(dir $@)
	$(CXX) $(MCM_CXXFLAGS) -Dmain=mcm_main -c $< -o $@

$(BUILD):
	mkdir -p $(BUILD)

clean:
	rm -rf $(BUILD)

test: $(BIN)
	@echo "Round-trip smoke test on fixed enwik8 256KiB slice:"
	@$(BIN) c ../shared/source-inputs/slices/enwik8_256k.bin $(BUILD)/smoke.cmp
	@$(BIN) d $(BUILD)/smoke.cmp $(BUILD)/smoke.out
	@cmp ../shared/source-inputs/slices/enwik8_256k.bin $(BUILD)/smoke.out
	@echo "smoke OK"
