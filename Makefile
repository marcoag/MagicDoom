# SPDX-License-Identifier: Apache-2.0
# MagicDoom - game-only firmware for the CH582 LED badge, plus a desktop simulator.
#
#   make            build/magicdoom.bin       badge image (flash with: make flash)
#   make DEMO=1     build/magicdoom-demo.bin  badge image that plays itself for ever
#                                         (flash with: make DEMO=1 flash)
#   make run        build and start the desktop simulator (needs SDL2)
#   make demo       the same, with the game playing itself
#   make sim        only build the simulator, build/magicdoom-sim
#   make test       map checks, rule checks, a demo run and random input
#
# In the normal image the demo also starts by itself after 8 idle seconds on
# the title screen; any button takes over.

BM = third_party/badgemagic
WCH = third_party/wch
BUILD = build
TARGET = magicdoom

# Compiler: PREFIX=... to override. Defaults to a MounRiver toolchain unpacked
# next to this repository, else whatever riscv-none-embed-gcc is on PATH.
MRS_BIN = $(abspath ../MRS_Toolchain_Linux_x64_V1.92/RISC-V_Embedded_GCC/bin)
ifneq ($(wildcard $(MRS_BIN)/riscv-none-embed-gcc),)
PREFIX ?= $(MRS_BIN)/riscv-none-embed-
else
PREFIX ?= riscv-none-embed-
endif
CC = $(PREFIX)gcc
CP = $(PREFIX)objcopy
SZ = $(PREFIX)size

GAME_SRC = src/game.c $(BM)/font3x5.c $(BM)/font.c
GAME_HDR = src/game.h src/levels.h src/sprites.h

C_SOURCES = src/main.c $(GAME_SRC) \
	$(BM)/leddrv.c \
	$(BM)/power.c \
	$(WCH)/StdPeriphDriver/CH58x_gpio.c \
	$(WCH)/StdPeriphDriver/CH58x_pwr.c \
	$(WCH)/StdPeriphDriver/CH58x_sys.c \
	$(WCH)/StdPeriphDriver/CH58x_clk.c \
	$(WCH)/StdPeriphDriver/CH58x_timer0.c \
	$(WCH)/StdPeriphDriver/CH58x_adc.c \
	$(WCH)/StdPeriphDriver/CH58x_flash.c \
	$(WCH)/RVMSIS/core_riscv.c
ASM_SOURCES = $(WCH)/Startup/startup_CH583.S

MCU = -march=rv32imac -mabi=ilp32 -msmall-data-limit=8
INC = -Isrc -I$(BM) -I$(WCH)/StdPeriphDriver/inc -I$(WCH)/RVMSIS
CFLAGS = $(MCU) $(INC) -O2 -Wall -fdata-sections -ffunction-sections \
	-Werror=implicit-function-declaration -DHW_KEY_COUNT=2 -DCLK_OSC32K=2 -MMD -MP
# Wiring. The default is the 2-key USB-C badge with LED pin T on PB6 and KEY1
# connecting to GND. Set these to 0 for the standard second-gen wiring.
LED_T_PB6 ?= 1
KEY1_ACTIVE_LOW ?= 1
ifeq ($(LED_T_PB6), 1)
CFLAGS += -DLED_T_PB6
endif
ifeq ($(KEY1_ACTIVE_LOW), 1)
CFLAGS += -DKEY1_ACTIVE_LOW
endif
OBJTAG := -t$(LED_T_PB6)-k$(KEY1_ACTIVE_LOW)
ifeq ($(SWAP_BUTTONS), 1)
CFLAGS += -DMAGICDOOM_SWAP_BUTTONS
OBJTAG := $(OBJTAG)-swap
endif
ifeq ($(DEMO), 1)
CFLAGS += -DMAGICDOOM_DEMO
TARGET = magicdoom-demo
OBJTAG := $(OBJTAG)-demo
endif
OBJDIR = $(BUILD)/fw$(OBJTAG)
LDFLAGS = $(MCU) -mno-save-restore -fsigned-char -ffunction-sections -fdata-sections \
	-T Link.ld -nostartfiles -Xlinker --gc-sections -Wl,-Map=$(BUILD)/$(TARGET).map \
	--specs=nano.specs -lc -lm -lnosys $(WCH)/StdPeriphDriver/libISP583.a

OBJECTS = $(addprefix $(OBJDIR)/, $(notdir $(C_SOURCES:.c=.o) $(ASM_SOURCES:.S=.o)))
vpath %.c $(sort $(dir $(C_SOURCES)))
vpath %.S $(sort $(dir $(ASM_SOURCES)))

all: $(BUILD)/$(TARGET).bin

$(OBJDIR)/%.o: %.c Makefile
	@mkdir -p $(dir $@)
	$(CC) -c $(CFLAGS) $< -o $@

$(OBJDIR)/%.o: %.S Makefile
	@mkdir -p $(dir $@)
	$(CC) -x assembler-with-cpp -c $(CFLAGS) $< -o $@

# the .elf lives with its objects, and the .bin is always copied from the one
# that matches the options given, so switching options cannot leave a stale image
$(OBJDIR)/$(TARGET).elf: $(OBJECTS) Link.ld
	$(CC) $(OBJECTS) $(LDFLAGS) -o $@
	$(SZ) $@

$(BUILD)/$(TARGET).bin: $(OBJDIR)/$(TARGET).elf FORCE
	$(CP) -O binary -S $< $@

flash: $(BUILD)/$(TARGET).bin
	wchisp flash $<

.PHONY: all flash FORCE
-include $(OBJECTS:%.o=%.d)

# ---- desktop simulator and checks ----

HOSTCC ?= gcc
HOSTFLAGS = -O2 -g -Wall -Wextra -Isrc

sim: $(BUILD)/magicdoom-sim

run: $(BUILD)/magicdoom-sim
	$(BUILD)/magicdoom-sim

demo: $(BUILD)/magicdoom-sim
	$(BUILD)/magicdoom-sim demo

$(BUILD)/magicdoom-sim: sim/sim_sdl.c $(GAME_SRC) $(GAME_HDR)
	@mkdir -p $(BUILD)
	$(HOSTCC) $(HOSTFLAGS) -o $@ sim/sim_sdl.c $(GAME_SRC) $$(sdl2-config --cflags --libs) -lm

$(BUILD)/sim_test: sim/sim_test.c $(GAME_SRC) $(GAME_HDR)
	@mkdir -p $(BUILD)
	$(HOSTCC) $(HOSTFLAGS) -DMAGICDOOM_TEST -fsanitize=address,undefined -fno-sanitize-recover=undefined \
		-o $@ sim/sim_test.c $(GAME_SRC) -lm

test: $(BUILD)/sim_test
	$(BUILD)/sim_test levels
	$(BUILD)/sim_test rules
	$(BUILD)/sim_test demo 18000
	$(BUILD)/sim_test fuzz 2000000 | head -1

.PHONY: sim run demo test
