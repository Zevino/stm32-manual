# =============================================================================
# STM32 学习手册 · 示例工程 Makefile
#
# 用法（在 examples/ 目录下执行）：
#   make                 # 编译全部示例 → build/<示例名>/<示例名>.elf/.bin/.hex
#   make 01-gpio-blink   # 只编译一个示例
#   make flash           # 用 st-flash 烧录到板子（需已安装 stlink-tools）
#   make clean           # 清理 build/
#
# 工具链：默认用 arm-none-eabi-gcc；也可以指定 clang：
#   make CC="clang --target=arm-none-eabi"
# 只用到 -nostdlib / -ffreestanding，不依赖 newlib，任何 ARM 工具链都能编译。
# =============================================================================

# ---- 工具链 ----
PREFIX  ?= arm-none-eabi-
CC      ?= $(PREFIX)gcc
OBJCOPY ?= $(PREFIX)objcopy
SIZE    ?= $(PREFIX)size

# 如果你的工具链装在别处，可以在这里改，或 make PREFIX=/path/to/bin/arm-none-eabi-
# 例：make PREFIX=C:/ST/STM32CubeIDE/plugins/.../bin/arm-none-eabi-
#     make CC="clang --target=arm-none-eabi" OBJCOPY="llvm-objcopy" SIZE="llvm-size"

# ---- 目标 MCU：STM32F103C8T6 ----
MCU      := -mcpu=cortex-m3 -mthumb
# -ffunction-sections/-fdata-sections + --gc-sections：没用到的函数被链接器丢掉，省 Flash
CFLAGS   := $(MCU) -O2 -g3 -Wall -Wextra -ffunction-sections -fdata-sections -fno-common
CFLAGS   += -ffreestanding -nostdlib -Icommon/inc
ASFLAGS  := $(MCU) -g3
LDFLAGS  := $(MCU) -nostdlib -Wl,--gc-sections -T common/stm32f103c8.ld

BUILD_DIR = build

# ---- 公共源文件（所有示例都要）----
COMMON_SRC := common/startup_stm32f103xb.S \
              common/src/system_stm32f103.c \
              common/src/minilibc.c

# 示例清单 = examples/ 下所有带 main.c 的子目录
EXAMPLES := $(sort $(patsubst %/main.c,%,$(wildcard */main.c)))

# ---- 默认目标：全部编译 ----
.PHONY: all clean flash list
all: $(foreach e,$(EXAMPLES),$(BUILD_DIR)/$(e)/$(e).elf)

list:
	@echo "可用示例："
	@for e in $(EXAMPLES); do echo "  make $$e"; done

# ---- 每个示例的规则（模板展开）----
# $(1) = 示例名的目录名，如 01-gpio-blink
define EXAMPLE_rules
# 该示例的源文件：公共 + 自己的 main.c
$(1)_SRC := $$(COMMON_SRC) $(1)/main.c
$(1)_OBJ := $$(patsubst %.S,$$(BUILD_DIR)/$(1)/%.o,$$(patsubst %.c,$$(BUILD_DIR)/$(1)/%.o,$$($(1)_SRC)))

$(BUILD_DIR)/$(1)/%.o: %.c
	@mkdir -p $$(dir $$@)
	$$(CC) $$(CFLAGS) $$(EXTRA_CFLAGS) -c $$< -o $$@

$(BUILD_DIR)/$(1)/%.o: %.S
	@mkdir -p $$(dir $$@)
	$$(CC) $$(ASFLAGS) -c $$< -o $$@

# 链接：生成 .elf，再导出 .bin 与 .hex
$(BUILD_DIR)/$(1)/$(1).elf: $$($(1)_OBJ)
	$$(CC) $$(LDFLAGS) -Wl,-Map=$$(BUILD_DIR)/$(1)/$(1).map $$^ -o $$@
	$$(OBJCOPY) -O binary $$@ $$(BUILD_DIR)/$(1)/$(1).bin
	$$(OBJCOPY) -O ihex   $$@ $$(BUILD_DIR)/$(1)/$(1).hex
	@$$(SIZE) $$@ || true

# 单独编译某个示例：make 01-gpio-blink
$(1): $(BUILD_DIR)/$(1)/$(1).elf
endef
$(foreach e,$(EXAMPLES),$(eval $(call EXAMPLE_rules,$(e))))

# ---- 烧录：make flash 烧第一个（或 make flash NAME=01-gpio-blink）----
NAME ?= $(firstword $(EXAMPLES))
flash: $(BUILD_DIR)/$(NAME)/$(NAME).bin
	st-flash write $(BUILD_DIR)/$(NAME)/$(NAME).bin 0x08000000

# ---- 清理 ----
clean:
	rm -rf $(BUILD_DIR)
