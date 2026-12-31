# OpenInstaller - build with bebbo/amigadev m68k-amigaos-gcc.
#   make            native toolchain in PATH
#   make docker     same, inside a container (IMAGE=...)
CC      = m68k-amigaos-gcc
CFLAGS  = -m68000 -Os -noixemul -fomit-frame-pointer -Wall -Wno-pointer-sign -Wno-unused-parameter -MMD -MP
LDFLAGS = -noixemul -s
IMAGE  ?= stefanreinauer/amiga-gcc:gcc-v16.2
OBJS    = $(patsubst src/%.c,build/%.o,$(wildcard src/*.c))

all: build/Installer catalogs/OpenInstaller.cd

build/Installer: $(OBJS)
	$(CC) $(LDFLAGS) $(OBJS) -o $@ -lamiga

# where scripts spend their time
build/eval.o build/mem.o: CFLAGS += -O2

build/%.o: src/%.c Makefile
	@mkdir -p build
	$(CC) $(CFLAGS) -c $< -o $@

catalogs/OpenInstaller.cd: src/strings.h tools/mkcd.py
	-python3 tools/mkcd.py src/strings.h src/version.h > $@.tmp && mv $@.tmp $@

docker:
	docker run --rm -u $$(id -u):$$(id -g) -v "$(CURDIR)":/work -w /work $(IMAGE) make build/Installer
	$(MAKE) catalogs/OpenInstaller.cd

# needs an emulator, a Kickstart ROM and Workbench files: see tests/emu.py
test:
	python3 tests/run.py

clean:
	rm -rf build

.PHONY: all docker test clean
-include $(OBJS:.o=.d)
