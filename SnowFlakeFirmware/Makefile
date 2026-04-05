##
## SnowFlake Firmware — macOS / arm-none-eabi build
## Target: ATSAMD20Ex (Cortex-M0+)
##
## Prerequisites (macOS):
##   brew install gcc-arm-embedded
##   brew install edbg   (or build from https://github.com/ataradov/edbg)
##
## Usage:
##   make              — build for E15 (production: 32 KB flash, 4 KB RAM)
##   make VARIANT=e17  — build for E17 (dev/test:   128 KB flash, 16 KB RAM)
##

# ---------------------------------------------------------------------------
# Variant selection  (default: e15 — production boards)
# ---------------------------------------------------------------------------
VARIANT ?= e15

ifeq ($(VARIANT),e15)
  DEVICE     = __ATSAMD20E15__
  LDSCRIPT_V = samd20e15b_flash.ld
  FLASH_SIZE = 32768
  RAM_SIZE   = 4096
else ifeq ($(VARIANT),e17)
  DEVICE     = __ATSAMD20E17__
  LDSCRIPT_V = samd20e17_flash.ld
  FLASH_SIZE = 131072
  RAM_SIZE   = 16384
else
  $(error Unknown VARIANT '$(VARIANT)' — valid values: e15, e17)
endif

# ---------------------------------------------------------------------------
# Binary name
# ---------------------------------------------------------------------------
BINARY     = SnowFlakeFirmware

# ---------------------------------------------------------------------------
# Toolchain
# ---------------------------------------------------------------------------
PREFIX     = arm-none-eabi-
CC         = $(PREFIX)gcc
CXX        = $(PREFIX)g++
OBJCOPY    = $(PREFIX)objcopy
NM         = $(PREFIX)nm
SIZE       = $(PREFIX)size

# ---------------------------------------------------------------------------
# Directories
# ---------------------------------------------------------------------------
SRCDIR     = src
SCENEDIR   = src/scene
STARTUPDIR = Device_Startup
OUTDIR     = build
DFP        = ../third_party/samd20_dfp

# ---------------------------------------------------------------------------
# Source files
# ---------------------------------------------------------------------------
CSRCS := \
	$(STARTUPDIR)/startup_samd20.c \
	$(STARTUPDIR)/system_samd20.c

CXXSRCS := $(wildcard $(SRCDIR)/*.cpp) $(wildcard $(SCENEDIR)/*.cpp)

OBJS := \
	$(patsubst %.c,  $(OUTDIR)/%.o, $(CSRCS))  \
	$(patsubst %.cpp,$(OUTDIR)/%.o, $(CXXSRCS))

# ---------------------------------------------------------------------------
# Include paths
# ---------------------------------------------------------------------------
INCLUDES := \
	-I$(SRCDIR) \
	-I$(STARTUPDIR) \
	-I$(DFP)/include \
	-I$(DFP)/CMSIS/Core/Include

# ---------------------------------------------------------------------------
# Compiler flags
# ---------------------------------------------------------------------------
CPUFLAGS  = -mcpu=cortex-m0plus -mthumb -mfloat-abi=soft
DEFINES   = -D$(DEVICE) \
            '-D__aligned(x)=__attribute__((aligned(x)))'

CFLAGS    = $(CPUFLAGS) $(DEFINES) $(INCLUDES) \
            -Os -Wall -Wextra -ffunction-sections -fdata-sections \
            -fvisibility=hidden \
            -fno-strict-aliasing \
            -flto \
            -fmerge-all-constants \
            -fno-asynchronous-unwind-tables

CXXFLAGS  = $(CFLAGS) -std=gnu++14 -fno-exceptions -fno-rtti

# ---------------------------------------------------------------------------
# Linker flags
# ---------------------------------------------------------------------------
LDSCRIPT  = $(STARTUPDIR)/$(LDSCRIPT_V)
LDFLAGS   = $(CPUFLAGS) \
            -T$(LDSCRIPT) \
            -Wl,--gc-sections \
            -Wl,-Map=$(OUTDIR)/$(BINARY).map \
            --specs=nano.specs \
            --specs=nosys.specs \
            -flto \
            -lm

# ---------------------------------------------------------------------------
# Targets
# ---------------------------------------------------------------------------
.DEFAULT_GOAL := all

all: $(OUTDIR)/$(BINARY).elf $(OUTDIR)/$(BINARY).bin $(OUTDIR)/$(BINARY).hex

$(OUTDIR)/$(BINARY).elf: $(OBJS)
	$(CXX) $(LDFLAGS) -o $@ $^
	@$(MAKE) --no-print-directory stats

$(OUTDIR)/$(BINARY).bin: $(OUTDIR)/$(BINARY).elf
	$(OBJCOPY) -O binary $< $@

$(OUTDIR)/$(BINARY).hex: $(OUTDIR)/$(BINARY).elf
	$(OBJCOPY) -O ihex $< $@

# Startup / Device_Startup C sources — compiled WITHOUT -flto.
# These files contain the interrupt vector table and Reset_Handler, whose
# behaviour is tied to physical memory layout.  LTO can eliminate or
# reorder them (even with KEEP in the linker script) because the vector
# table is never referenced from C code — only by the CPU hardware.
$(OUTDIR)/Device_Startup/%.o: Device_Startup/%.c
	@mkdir -p $(dir $@)
	$(CC) $(filter-out -flto,$(CFLAGS)) -c $< -o $@

# All other C sources
$(OUTDIR)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

# C++ sources
$(OUTDIR)/%.o: %.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@

# ---------------------------------------------------------------------------
# Memory usage stats (also runs automatically after every build)
# ---------------------------------------------------------------------------
.PHONY: stats
stats: $(OUTDIR)/$(BINARY).elf
	@$(SIZE) --format=berkeley $<
	@python3 -c "\
import subprocess; \
r = subprocess.check_output(['$(SIZE)', '--format=berkeley', '$<']).decode().strip().splitlines()[-1].split(); \
text,data,bss = int(r[0]),int(r[1]),int(r[2]); \
flash=text+data; ram=data+bss; \
fp=flash*100//$(FLASH_SIZE); rp=ram*100//$(RAM_SIZE); \
bar=lambda p:'='*(p//5)+'-'*(20-p//5); \
print(f'  Flash: {flash:>6} / $(FLASH_SIZE) bytes  [{bar(fp)}]  {fp}%'); \
print(f'  RAM:   {ram:>6} / $(RAM_SIZE)  bytes  [{bar(rp)}]  {rp}%') \
"

# ---------------------------------------------------------------------------
# Flash via edbg + Atmel-ICE (SWD)
# ---------------------------------------------------------------------------
flash: $(OUTDIR)/$(BINARY).bin
	edbg -b -t samd20 -pv -f $<

# ---------------------------------------------------------------------------
# Utility
# ---------------------------------------------------------------------------
clean:
	rm -rf $(OUTDIR)

.PHONY: all flash clean
