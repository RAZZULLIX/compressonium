CXX ?= g++
CC ?= gcc
CXXFLAGS ?= -O3 -march=native -std=c++17 -pipe
CFLAGS ?= -O3 -march=native -std=c11 -pipe
BUILD := build
BIN := $(BUILD)/compressonium
LIBBSC := src/third_party/libbsc
LIBSAIS := $(LIBBSC)/bwt/libsais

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

CPPFLAGS_LIBBSC := -I$(LIBBSC) -I$(LIBSAIS) -fopenmp -DLIBBSC_OPENMP_SUPPORT -DLIBSAIS_OPENMP
CFLAGS_LIBBSC := -I$(LIBBSC)/platform -I$(LIBSAIS) -fopenmp -DLIBSAIS_OPENMP

.PHONY: all clean test

all: $(BIN)

$(BIN): src/compressonium.cpp src/bwt_codec.hpp src/filters.hpp src/libbsc_backend.hpp src/range_codec.hpp src/lzp_filter.hpp src/dedup_filter.hpp src/word_transform.hpp src/ppmd_codec.hpp src/ctxmix_codec.hpp src/logmix_codec.hpp src/mtf_rle_filter.hpp $(LIBBSC_OBJS) | $(BUILD)
	$(CXX) $(CXXFLAGS) -I$(LIBBSC) -I$(LIBSAIS) -fopenmp src/compressonium.cpp $(LIBBSC_OBJS) -o $@

$(BUILD)/obj/%.o: %.cpp | $(BUILD)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(CPPFLAGS_LIBBSC) -c $< -o $@

$(BUILD)/obj/%.o: %.c | $(BUILD)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(CFLAGS_LIBBSC) -c $< -o $@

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
