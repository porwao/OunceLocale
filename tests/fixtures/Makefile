# SPDX-License-Identifier: GPL-3.0-or-later
# The stand-in game and SDK modules that tests/test_module.py links the real
# module with. game_gnu.nso is the game with only a GNU hash table.
include ../../module/module.mk
OUT := build
LINK = $(CROSS)gcc $(MODULE_LDFLAGS)

all: $(OUT)/sdk.nso $(OUT)/game.nso $(OUT)/game_gnu.nso

$(OUT):
	mkdir -p $@
$(OUT)/start.o: ../../module/source/start.s | $(OUT)
	$(CROSS)gcc -c $< -o $@
$(OUT)/%.o: %.c | $(OUT)
	$(CROSS)gcc $(MODULE_CFLAGS) -c $< -o $@
$(OUT)/sdk.elf $(OUT)/game.elf: $(OUT)/%.elf: $(OUT)/start.o $(OUT)/%.o ../../module/module.ld
	$(LINK) -Wl,--hash-style=sysv $(OUT)/start.o $(OUT)/$*.o -o $@
$(OUT)/game_gnu.elf: $(OUT)/start.o $(OUT)/game.o ../../module/module.ld
	$(LINK) -Wl,--hash-style=gnu $(OUT)/start.o $(OUT)/game.o -o $@
$(OUT)/%.nso: $(OUT)/%.elf ../../tools/make_nso.py
	$(MAKE_NSO) $< $@
clean:
	rm -rf $(OUT)
-include $(OUT)/*.d
.PHONY: all clean
.SECONDARY:
