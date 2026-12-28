# SPDX-License-Identifier: GPL-3.0-or-later
# build/locale_module.nso: the module that the app adds to games.
include module.mk
OUT := build

all: $(OUT)/locale_module.nso

$(OUT):
	mkdir -p $@

$(OUT)/start.o: source/start.s | $(OUT)
	$(CROSS)gcc -c $< -o $@

$(OUT)/locale_module.o: source/locale_module.c | $(OUT)
	$(CROSS)gcc $(MODULE_CFLAGS) -fvisibility=hidden -c $< -o $@

$(OUT)/locale_module.elf: $(OUT)/start.o $(OUT)/locale_module.o module.ld module.mk
	$(CROSS)gcc $(MODULE_LDFLAGS) -Wl,--no-undefined -Wl,-Bsymbolic -Wl,--hash-style=sysv \
	    -Wl,-init=localeModuleInit $(OUT)/start.o $(OUT)/locale_module.o -o $@

$(OUT)/locale_module.nso: $(OUT)/locale_module.elf ../tools/make_nso.py
	$(MAKE_NSO) $< $@

clean:
	rm -rf $(OUT)

-include $(OUT)/*.d
.PHONY: all clean
