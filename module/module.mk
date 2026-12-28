# SPDX-License-Identifier: GPL-3.0-or-later
# How to build a module that a game's rtld loads. module/Makefile uses it, and so
# do the tests' stand-ins for a game and its SDK.
DEVKITPRO ?= /opt/devkitpro
MODULE_DIR := $(dir $(abspath $(lastword $(MAKEFILE_LIST))))
CROSS := $(DEVKITPRO)/devkitA64/bin/aarch64-none-elf-
MAKE_NSO := python3 $(MODULE_DIR)../tools/make_nso.py
# Plain ARMv8-A: the same module also goes into Switch 1 games. x18 belongs to
# the platform.
MODULE_CFLAGS := -march=armv8-a -mtp=soft -fPIC -ffixed-x18 -std=gnu11 -O2 \
    -Wall -Wextra -Werror -ffreestanding -fno-builtin -fno-stack-protector \
    -fno-tree-loop-distribute-patterns -fno-asynchronous-unwind-tables -MMD -MP
MODULE_LDFLAGS := -nostdlib -nostartfiles -shared -Wl,-T,$(MODULE_DIR)module.ld \
    -Wl,-z,text -Wl,-z,nopack-relative-relocs -Wl,--build-id=sha1 -Wl,--eh-frame-hdr
