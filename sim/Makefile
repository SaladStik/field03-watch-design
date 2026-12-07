# Desktop simulator + MIPS tests. Needs a C++17 compiler and SDL2 (brew install sdl2 /
# apt install libsdl2-dev). `make run` opens the window, `make test` checks the MIPS code.
CXX      ?= c++
GFX      := .deps/gfx
GFX_TAG  := 1.11.11
CXXFLAGS := -std=c++17 -O2 -g -Wall -Wno-unused-function -DARDUINO=10819 -Istubs -I../src \
            $(shell sdl2-config --cflags)
LDLIBS   := $(shell sdl2-config --libs)

# Every firmware file except the ones that touch real hardware (sim_hw.cpp replaces those).
HW_ONLY  := ../src/controls.cpp ../src/ir_receiver.cpp ../src/ir_transmitter.cpp ../src/rf_radio.cpp \
            ../src/nfc_reader.cpp ../src/battery.cpp ../src/fs_io.cpp ../src/bt.cpp
FW_SRC   := $(filter-out $(HW_ONLY),$(wildcard ../src/*.cpp))
GEN_HDR  := ../src/mips_program_gen.h
FW_HDR   := $(wildcard ../src/*.h) $(wildcard stubs/*.h) $(GEN_HDR)

all: flipper_sim test_mips

$(GFX)/Adafruit_GFX.cpp:
	git clone -q --depth 1 -b $(GFX_TAG) https://github.com/adafruit/Adafruit-GFX-Library.git $(GFX)

# The MIPS program lives in ../asm/*.asm; this embeds it for the C++ build.
$(GEN_HDR): $(wildcard ../asm/*.asm) ../tools/embed_asm.py
	python3 ../tools/embed_asm.py

flipper_sim: $(FW_SRC) $(FW_HDR) sim_hw.cpp sim_main.cpp
	$(CXX) $(CXXFLAGS) -o $@ $(FW_SRC) sim_hw.cpp sim_main.cpp $(LDLIBS)

# The test draws with the real Adafruit GFX library as the reference for asm/gfx.asm.
test_mips: $(GFX)/Adafruit_GFX.cpp test_mips.cpp ../src/mips_*.cpp ../src/rf_codec.cpp ../src/rf_pulse.cpp ../src/nfc_card.cpp $(FW_HDR)
	$(CXX) $(CXXFLAGS) -I$(GFX) -o $@ test_mips.cpp ../src/mips_*.cpp ../src/rf_codec.cpp ../src/rf_pulse.cpp ../src/nfc_card.cpp \
	    $(GFX)/Adafruit_GFX.cpp

run: flipper_sim
	./flipper_sim

test: test_mips
	./test_mips

clean:
	rm -f flipper_sim test_mips

.PHONY: all run test clean
