PS5_PAYLOAD_SDK ?= $(abspath ../../ps5-payload-sdk)
export LLVM_CONFIG ?= $(shell brew --prefix llvm@18 2>/dev/null || echo /usr/lib/llvm-18)/bin/llvm-config
include $(PS5_PAYLOAD_SDK)/toolchain/prospero.mk

GAME_DIR := $(shell python3 ../tools/juego.py dir)
ifeq ($(GAME_DIR),)
$(error no game version to work with)
endif

APP := $(shell sed -n 's/^.define APP_NAME "\(.*\)"/\1/p' name.h)
WORK := $(or $(TMPDIR),/tmp)/full
LAYERS ?= $(WORK)/layers.bin
VERSIONS := $(shell python3 ../tools/juego.py lista)
RULES := 2185056011
CONVERT_CXX := prepare.cpp $(wildcard convert/*.cpp)
FLAGS := -Wall -Wextra -O2 -I$(GAME_DIR)/.. -ffile-prefix-map=$(abspath ..)/=
# out/ also gets the symbols of the in-game part of every game version, sorted: they name the offsets in a crash note
all:
	mkdir -p $(WORK) ../out
	for v in $(VERSIONS); do MOVER=1 TMPDIR=$(WORK) VP_GAME=$$v DLL_MOD=- PORT=dll sh ./build_blob.sh && cp $(WORK)/blob/host.bin $(WORK)/layer-$$v.bin && $(patsubst %config,%nm,$(LLVM_CONFIG)) -nC $(WORK)/blob/host.elf > ../out/layer-$$v.txt || exit 1; done
	cat $(foreach v,$(VERSIONS),$(WORK)/layer-$(v).bin) > $(LAYERS)
	@echo "game versions inside: $(VERSIONS)"
	$(MAKE) $(WORK)/$(APP).elf
	cp $(WORK)/$(APP).elf ../out/$(APP).elf
$(WORK)/$(APP).elf: FORCE
	mkdir -p $(WORK)/obj && rm -f $(WORK)/obj/*.o
	cd $(WORK)/obj && $(CXX) $(FLAGS) -std=c++17 -DCONVERT_RULES=$(RULES)u -c $(abspath $(CONVERT_CXX))
	$(CC) $(FLAGS) -DVP_HOST_BIN='"$(LAYERS)"' -c app.c -o $(WORK)/obj/app.o
	$(CC) -DVP_HOST_BIN='"$(LAYERS)"' -c embed.S -o $(WORK)/obj/embed.o
	$(CXX) -o $@ $(WORK)/obj/*.o
FORCE:
loader-only: $(WORK)/$(APP).elf

.PHONY: all loader-only FORCE
