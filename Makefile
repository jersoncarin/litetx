# LiteTX build — make [t8l|test|webui|format|format-check|clean] (V=1 verbose, -j8 parallel)

.DEFAULT_GOAL := t8l
.PHONY: all t8l test webui format format-check clean

CORE_DIR := src/core
T8L_DIR  := src/targets/t8l_n32g435
T8L_SDK  := $(T8L_DIR)/sdk
OUT      := build/t8l
OBJ_DIR  := build/obj/t8l

APP_SRC := $(wildcard $(CORE_DIR)/*/*.c) $(wildcard $(T8L_DIR)/*.c)
SDK_SRC := $(wildcard $(T8L_SDK)/std_periph/src/*.c) $(wildcard $(T8L_SDK)/usbfs/src/*.c)
APP_OBJ := $(addprefix $(OBJ_DIR)/,$(notdir $(APP_SRC:.c=.o)))
SDK_OBJ := $(addprefix $(OBJ_DIR)/,$(notdir $(SDK_SRC:.c=.o)))
ALL_OBJ := $(APP_OBJ) $(SDK_OBJ)

vpath %.c $(patsubst %/,%,$(sort $(dir $(APP_SRC) $(SDK_SRC))))

ifeq ($(OS),Windows_NT)
  SHELL      := cmd.exe
  XPACK      := $(wildcard tools/xpack-arm-none-eabi-gcc-*/bin/arm-none-eabi-gcc.exe)
  ARM_PREFIX ?= $(subst /,\,$(if $(XPACK),$(patsubst %gcc.exe,%,$(firstword $(XPACK))),arm-none-eabi-))
  mkdir       = if not exist "$(subst /,\,$1)" mkdir "$(subst /,\,$1)"
  rmdir       = if exist "$(subst /,\,$1)" rmdir /s /q "$(subst /,\,$1)"
  RUN_TESTS   = wsl bash tests/run.sh $(T)
else
  ARM_PREFIX ?= arm-none-eabi-
  mkdir       = mkdir -p $1
  rmdir       = rm -rf $1
  RUN_TESTS   = bash tests/run.sh $(T)
endif

Q       := $(if $(filter 1,$(V)),,@)
CC      := $(ARM_PREFIX)gcc
OBJCOPY := $(ARM_PREFIX)objcopy
MCU     := -mcpu=cortex-m4 -mthumb -mfloat-abi=hard -mfpu=fpv4-sp-d16
INC     := -I$(CORE_DIR)/include -I$(T8L_DIR) \
           -I$(T8L_SDK)/CMSIS/core -I$(T8L_SDK)/CMSIS/device \
           -I$(T8L_SDK)/std_periph/inc -I$(T8L_SDK)/usbfs/inc
COMMON  := $(MCU) -Os -ffunction-sections -fdata-sections -DN32G43X -DUSE_STDPERIPH_DRIVER $(INC) -MMD -MP
CFLAGS  := $(COMMON) -std=c99 -Wall -Wextra
LDFLAGS := $(MCU) -T$(T8L_DIR)/n32g435_app.ld -Wl,--gc-sections -Wl,--print-memory-usage \
           -Wl,--no-warn-rwx-segments -Wl,-Map=$(OUT)/litetx_t8l.map -nostartfiles --specs=nano.specs

all: t8l
t8l: $(OUT)/litetx_t8l.bin $(OUT)/litetx_t8l.hex

$(OUT)/litetx_t8l.elf: $(ALL_OBJ) $(T8L_DIR)/n32g435_app.ld | $(OUT)
	@echo LINK $@
	$(Q)$(CC) $(ALL_OBJ) $(LDFLAGS) -o $@

$(OUT)/litetx_t8l.bin: $(OUT)/litetx_t8l.elf
	$(Q)$(OBJCOPY) -O binary $< $@
	@echo Built $@

$(OUT)/litetx_t8l.hex: $(OUT)/litetx_t8l.elf
	$(Q)$(OBJCOPY) -O ihex $< $@

$(SDK_OBJ): CFLAGS := $(COMMON) -std=gnu99 -w
$(OBJ_DIR)/%.o: %.c | $(OBJ_DIR)
	@echo CC   $<
	$(Q)$(CC) $(CFLAGS) -c $< -o $@

$(OBJ_DIR) $(OUT):
	@$(call mkdir,$@)

test:         ; $(RUN_TESTS)
webui:        ; cd webui && npx tsc -b && npx vite build
format:       ; python tools/format.py
format-check: ; python tools/format.py --check

clean:
	@$(call rmdir,build/obj)
	@$(call rmdir,$(OUT))
	@$(call rmdir,build/tests)

-include $(ALL_OBJ:.o=.d)
