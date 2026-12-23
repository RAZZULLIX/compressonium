CXX ?= g++
CC ?= gcc
CXXFLAGS ?= -O3 -march=native -std=c++17 -pipe
CFLAGS ?= -O3 -march=native -std=c11 -pipe
BUILD := build
BIN := $(BUILD)/compressonium
LIBSAIS := src/third_party/libsais/libsais.c
LIBSAIS_H := src/third_party/libsais/libsais.h

.PHONY: all clean test

all: $(BIN)

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/libsais.o: $(LIBSAIS) $(LIBSAIS_H) | $(BUILD)
	$(CC) $(CFLAGS) -Isrc/third_party/libsais -c $(LIBSAIS) -o $@

$(BIN): src/compressonium.cpp $(BUILD)/libsais.o $(LIBSAIS_H) | $(BUILD)
	$(CXX) $(CXXFLAGS) -Isrc/third_party/libsais src/compressonium.cpp $(BUILD)/libsais.o -o $@

clean:
	rm -rf $(BUILD)
