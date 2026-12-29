PS5_PAYLOAD_SDK ?= $(CURDIR)/sdk
BUILD := $(or $(TMPDIR),/tmp)

all:
	@[ -d ref/stb ] && [ -d "$(PS5_PAYLOAD_SDK)" ] || { echo "run ./dependencies.sh first"; exit 1; }
	tools/turn.sh $(MAKE) -C payload all PS5_PAYLOAD_SDK="$(abspath $(PS5_PAYLOAD_SDK))" TMPDIR="$(BUILD)"
	@ls -l out/*.elf

.PHONY: all
