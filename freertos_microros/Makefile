# FreeRTOS for swc1 (RV32I)
#   make             build/freertos_swc1.elf and .2.hex (UART monitor "w 0" image)
#   make FAST=0      keep the trap / tick path in PSRAM (default: 12KB scratch RAM)
#   make TICK_HZ=n   tick rate (default 100)
#   make APP=udp     UDP echo (lwIP + ENC424J600), build_udp/freertos_swc1_udp.2.hex
#   make APP=udp sim run it on the RTL with an ENC424J600 model
#   make APP=xrce AGENT_IP=192.168.0.x   Micro XRCE-DDS client (ROS 2 topics)
#   make APP=uros AGENT_IP=192.168.0.x   micro-ROS (uros/build_lib.sh makes its library)
#   make APP=bme AGENT_IP=192.168.0.x    BME280 thermometer on micro-ROS (runs from flash)
#   make MEM=flash   code in the cs0 flash (0x0), data in the cs1 PSRAM (0x01000000); default for APP=bme.
#                    build_*_flash/*_flash.hex is written with swc1/flashwr
#   make MEM=ram     everything in the cs0 PSRAM; default for the other APPs
#   make sim         run the self test on the swc1 RTL with verilator
#
# Do not use an rv32im toolchain: its libgcc contains mul/div, which swc1 lacks.
CROSS    ?= /opt/riscv32i/bin/riscv32-unknown-elf-
# Third party sources: third_party/ (tools/fetch_deps.sh), or else the copies next to this directory
dep       = $(firstword $(wildcard third_party/$(1) $(2)) third_party/$(1))
KERNEL   ?= $(call dep,FreeRTOS-Kernel,../FreeRTOS-Kernel)
SWC1     ?= ..
LWIP     ?= $(call dep,lwip,../../demo/udp_loop_demo/lwip)
UXR      ?= $(call dep,Micro-XRCE-DDS-Client,../Micro-XRCE-DDS-Client)
UCDR     ?= $(call dep,Micro-CDR,../Micro-CDR)
APP      ?= demo
MEM      ?= $(if $(filter bme,$(APP)),flash,ram)
ifeq ($(filter ram flash,$(MEM)),)
$(error MEM must be ram or flash)
endif
SFX      := $(if $(filter flash,$(MEM)),_flash)
BUILD    ?= $(if $(filter demo,$(APP)),build,build_$(APP))$(SFX)
TICK_HZ  ?= 100
FAST     ?= 1
DEFS     ?=

PORT     := $(KERNEL)/portable/GCC/RISC-V
ARCH     := -march=rv32i_zicsr -mabi=ilp32 -mstrict-align -mcmodel=medany
CFLAGS   := $(ARCH) -Os -g -Wall -Wextra -ffunction-sections -fdata-sections \
            -fno-tree-loop-distribute-patterns \
            -DconfigTICK_RATE_HZ=$(TICK_HZ) $(DEFS) \
            -Idemo -Iport -I$(KERNEL)/include -I$(PORT) \
            -I$(PORT)/chip_specific_extensions/RISCV_no_extensions
LDFLAGS  := $(ARCH) -nostartfiles --specs=nano.specs -Wl,--gc-sections \
            -Wl,--no-warn-rwx-segments -L$(BUILD) -Tport/link_$(MEM).ld

COMMON := port/start.S port/port_swc1.c port/arith.c port/muldi3.S demo/diag.c demo/regtest.S demo/probe.S \
        $(PORT)/port.c $(PORT)/portASM.S $(KERNEL)/portable/MemMang/heap_4.c \
        $(addprefix $(KERNEL)/,tasks.c queue.c list.c timers.c)

ifneq ($(filter udp xrce uros bme,$(APP)),)
LWIPDIR  := $(LWIP)/src
ifneq ($(MAKECMDGOALS),clean)
ifeq ($(wildcard $(LWIPDIR)/Filelists.mk),)
$(error lwIP not found in $(LWIP): run tools/fetch_deps.sh)
endif
ifeq ($(if $(filter uros bme,$(APP)),$(wildcard uros/lib/libmicroros.a),ok),)
$(error uros/lib/libmicroros.a not found: run uros/build_lib.sh (needs docker))
endif
endif
-include $(LWIPDIR)/Filelists.mk
NETSRCS := $(addprefix drivers/net/,ether_printf.c swc1_spi.c swc1_time.c enc424j600.c enc424j600if.c) \
        $(COREFILES) $(CORE4FILES) $(LWIPDIR)/netif/ethernet.c
# no-builtin: gcc would turn printf("text\n") into newlib's puts(), which has no output here
CFLAGS += -fno-builtin-printf -Iudp -I$(LWIPDIR)/include -Idrivers/net
FASTLD := port/fast$(FAST)$(if $(filter 1,$(FAST)),_udp).ld
OUT    := $(BUILD)/freertos_swc1_$(APP)$(SFX)
ifeq ($(APP),udp)
SRCS   := $(COMMON) udp/udp_main.c $(NETSRCS)
else ifneq ($(filter uros bme,$(APP)),)
AGENT_IP ?= 192.168.0.2
comma  := ,
SRCS   := $(COMMON) $(if $(filter bme,$(APP)),bme/bme_main.c $(wildcard drivers/sensor/*.c),uros/uros_main.c) uros/uros_port.c xrce/net.c xrce/swc1if.c $(filter-out %enc424j600if.c,$(NETSRCS))
CFLAGS += -Iuros $(if $(filter bme,$(APP)),-Idrivers/sensor) -isystem uros/lib/include -D_POSIX_TIMERS=1 -D_POSIX_MONOTONIC_CLOCK=200112L \
          -DAGENT_IP=$(subst .,$(comma),$(AGENT_IP)) -DconfigSUPPORT_STATIC_ALLOCATION=1
FASTLD := port/fast$(FAST)$(if $(filter 1,$(FAST)),_uros).ld
LIBS   := uros/lib/libmicroros.a
else
AGENT_IP ?= 192.168.0.2
comma  := ,
SRCS   := $(COMMON) xrce/xrce_main.c xrce/net.c xrce/swc1if.c $(filter-out %enc424j600if.c,$(NETSRCS)) \
          $(wildcard $(UXR)/src/c/core/session/*.c $(UXR)/src/c/core/session/stream/*.c \
            $(UXR)/src/c/core/serialization/*.c) \
          $(UXR)/src/c/profile/transport/custom/custom_transport.c $(UXR)/src/c/util/ping.c \
          $(wildcard $(UCDR)/src/c/*.c $(UCDR)/src/c/types/*.c)
CFLAGS += -Ixrce -I$(UXR)/include -I$(UCDR)/include -DAGENT_IP=$(subst .,$(comma),$(AGENT_IP)) -DconfigSUPPORT_STATIC_ALLOCATION=1
FASTLD := port/fast$(FAST)$(if $(filter 1,$(FAST)),_xrce).ld
endif
else
SRCS   := $(COMMON) demo/main.c
FASTLD := port/fast$(FAST).ld
OUT    := $(BUILD)/freertos_swc1$(SFX)
endif
OBJS := $(addprefix $(BUILD)/,$(addsuffix .o,$(basename $(notdir $(SRCS)))))
VPATH := $(sort $(dir $(SRCS)))

# flash: exactly the image; ram: plus zeros for the UART monitor
all: $(OUT)$(if $(SFX),,.2).hex

# Rebuild everything when the options change (TICK_HZ=, DEFS=, CROSS=)
$(BUILD)/flags: FORCE | $(BUILD)
	@echo '$(CROSS) $(CFLAGS)' | cmp -s - $@ || echo '$(CROSS) $(CFLAGS)' > $@
FORCE:

$(BUILD)/%.o: %.c $(BUILD)/flags $(wildcard port/*.h demo/*.h drivers/*/*.h udp/*.h udp/arch/*.h xrce/*.h xrce/*/*.h xrce/uxr/client/*.h uros/*.h) Makefile | $(BUILD)
	$(CROSS)gcc $(CFLAGS) -c -o $@ $<
$(BUILD)/%.o: %.S $(BUILD)/flags $(wildcard demo/*.h) Makefile | $(BUILD)
	$(CROSS)gcc $(CFLAGS) -c -o $@ $<
$(BUILD):
	mkdir -p $@

$(OUT).elf: $(OBJS) $(LIBS) port/link_$(MEM).ld port/sections.ld $(FASTLD)
	cp $(FASTLD) $(BUILD)/fast.ld
	: > $(BUILD)/fastbss.ld; : > $(BUILD)/fastnoinit.ld
	test ! -f $(FASTLD:.ld=_bss.ld) || { cp $(FASTLD:.ld=_bss.ld) $(BUILD)/fastbss.ld; echo "*(.noinit.fast)" > $(BUILD)/fastnoinit.ld; }
	$(CROSS)gcc $(LDFLAGS) -Wl,-Map,$(OUT).map -o $@ $(OBJS) $(LIBS)
	$(CROSS)objdump -d $@ > $(OUT).dump
	@! grep -E '\s(mul|mulh|mulhu|mulhsu|div|divu|rem|remu|amo[a-z.]+|lr\.w|sc\.w)\s' $(OUT).dump \
	  || { echo "ERROR: instruction not supported by swc1"; rm $@; exit 1; }
	@awk '/^[0-9a-f]+ </ { f=$$2; sub(/:/,"",f) } f ~ /^<__(mul|u?div|u?mod)[sd]i3>$$/ && $$3 ~ /^jal?$$/ && index($$0,f) { print "ERROR: " f " calls itself"; bad=1 } END { exit bad }' $(OUT).dump \
	  || { rm $@; exit 1; }
	$(CROSS)size $@

$(OUT).hex: $(OUT).elf
	$(CROSS)objcopy -O binary $< $(OUT).bin
	od -An -tx4 -w4 -v $(OUT).bin > $@
$(OUT).2.hex: $(OUT).hex
	cp $< $@
	yes ' 00000000' | head -4096 >> $@

sim:
	$(MAKE) -C sim SWC1=$(abspath $(SWC1)) BUILD=$(abspath $(BUILD)) CROSS=$(CROSS) FAST=$(FAST) TICK_HZ=$(TICK_HZ) MEM=$(MEM) $(filter-out demo,$(APP))

clean:
	rm -rf $(BUILD)
.PHONY: all sim clean FORCE
