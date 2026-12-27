# Runs the self test on the swc1 RTL. Normally started with "make sim" one level up.
SWC1    ?= ../..
BUILD   ?= $(abspath ../build)
CROSS   ?= /opt/riscv32i/bin/riscv32-unknown-elf-
FAST    ?= 1
TICK_HZ ?= 100
MEM     ?= $(if $(filter bme,$(MAKECMDGOALS)),flash,ram)
SFX     := $(if $(filter flash,$(MEM)),_flash)
ifneq ($(SFX),)
ifeq ($(filter xrce uros bme,$(MAKECMDGOALS)),)
$(error MEM=flash is simulated for APP=xrce, uros and bme only)
endif
endif
LOOPS   ?= 3
PERIOD  ?= 50
VARIANT =
EXTRA   =
MAXCYC  ?= 130000000
# not directly in $(BUILD): Vsimtop.mk also searches "..", and would take the firmware's main.o there
VDIR    := $(BUILD)/sim/verilator
FW      := $(BUILD)/fw_f$(FAST)_t$(TICK_HZ)$(VARIANT)

RTL := $(SWC1)/fpga/fpga_top.v $(wildcard $(SWC1)/cpu/*.v $(SWC1)/bus/*.v \
       $(SWC1)/io/*.v $(SWC1)/mon/*.v) \
       $(addprefix $(SWC1)/qspi/,qspi_if.v scratch_mif.v scratch_1r1w.v scratch2_1r1w.v)
TB  := simtop.v clk_wiz_0.v psram_model.v

run: $(VDIR)/Vsimtop
	$(MAKE) -C .. BUILD=$(FW) CROSS=$(CROSS) FAST=$(FAST) TICK_HZ=$(TICK_HZ) \
	  DEFS="-DSIM_LOOPS=$(LOOPS) -DCHECK_PERIOD=$(PERIOD) $(EXTRA)" >/dev/null
	python3 mknib.py $(FW)/freertos_swc1.bin $(FW)/mem.nib
	cd $(FW) && $(VDIR)/Vsimtop +maxcyc=$(MAXCYC) | tee sim.log
	@grep -q 'TEST PASSED' $(FW)/sim.log
	@awk '/^final/ { split($$2,a,"="); split($$3,b,"=") } /pin pulses/ { split($$4,c,"="); split($$6,d,"="); \
	  if (c[2]-a[2] > 1 || a[2] > c[2] || d[2]-b[2] > 1 || b[2] > d[2]) { print "LOST INTERRUPTS"; exit 1 } \
	  print "interrupt counts match" }' $(FW)/sim.log

$(VDIR)/Vsimtop: $(RTL) $(TB) main.cpp
	mkdir -p $(VDIR)
	verilator --cc --exe --top-module simtop -O3 --x-assign fast -Wno-fatal -Wno-lint \
	  -Wno-style --Mdir $(VDIR) -CFLAGS -O2 $(abspath main.cpp) $(TB) $(RTL)
	$(MAKE) -C $(VDIR) -f Vsimtop.mk Vsimtop

# UDP echo firmware against an ENC424J600 model and test host (main_udp.cpp)
VUDP := $(BUILD)/verilator_udp
FWU  := $(BUILD)/fwudp_f$(FAST)$(VARIANT)
udp: $(VUDP)/Vsimtop
	$(MAKE) -C .. APP=udp BUILD=$(FWU) CROSS=$(CROSS) FAST=$(FAST) TICK_HZ=$(TICK_HZ) \
	  DEFS="-DSTAT_PERIOD=60 $(EXTRA)" >/dev/null
	python3 mknib.py $(FWU)/freertos_swc1_udp.bin $(FWU)/mem.nib
	cd $(FWU) && for i in 0 1 2; do PART=$$i/3 $(VUDP)/Vsimtop > sim$$i.log & done; \
	  NOENC=1 PART=0/99 $(VUDP)/Vsimtop > sim3.log & \
	  FLOOD=1 $(VUDP)/Vsimtop > sim4.log & wait; cat sim[0-4].log
	@# lower priority tasks must run during continuous traffic: a status line is due every
	@# 60 ticks and takes about 0.1 s of CPU time, of which they get 10-20 % here
	@# (host messages can cut into a status line: take them out first)
	@perl -0pe 's/\[host\][^\n]*\n//g' $(FWU)/sim4.log | awk 'match($$0, /tick=[0-9]+/) { v=substr($$0,RSTART+5,RLENGTH-5); if (v-t > 300) bad=1; t=v; n++ } END { if (bad || n < 2) { print "STARVED"; exit 1 } }'
	@grep -aq 'does not answer' $(FWU)/sim3.log
	@test `grep -al 'UDP TEST PASSED' $(FWU)/sim[0-4].log | wc -l` = 5
	@! grep -aE 'CORRUPT|FATAL|NG' $(FWU)/sim[0-4].log

$(VUDP)/Vsimtop: $(RTL) simtop_udp.v bme280_model.v clk_wiz_0.v psram_model.v main_udp.cpp enc_model.h
	mkdir -p $(VUDP)
	verilator --cc --exe --top-module simtop -O3 --x-assign fast -Wno-fatal -Wno-lint \
	  -Wno-style --Mdir $(VUDP) -CFLAGS -O2 $(abspath main_udp.cpp) simtop_udp.v bme280_model.v clk_wiz_0.v psram_model.v $(RTL)
	$(MAKE) -C $(VUDP) -f Vsimtop.mk Vsimtop

# XRCE client / micro-ROS firmware (APP=xrce, uros, bme) against a real micro-ROS agent on 127.0.0.1:$(AGENT_PORT) (see README.md)
AGENT_PORT ?= 8888
XRCE_CLK   ?= 150000000
VX  := $(BUILD)/verilator_xrce
XAPP := $(or $(filter uros bme,$(MAKECMDGOALS)),xrce)
FWX := $(BUILD)/fw$(XAPP)_f$(FAST)$(SFX)$(VARIANT)
xrce uros bme: $(VX)/Vsimtop
	$(MAKE) -C .. APP=$(XAPP) MEM=$(MEM) AGENT_IP=192.168.0.10 BUILD=$(FWX) CROSS=$(CROSS) FAST=$(FAST) TICK_HZ=$(TICK_HZ) \
	  DEFS="-DSTAT_PERIOD=100 $(EXTRA)" >/dev/null
	python3 mknib.py $(FWX)/freertos_swc1_$(XAPP)$(SFX).bin $(FWX)/mem.nib
	python3 mknib.py /dev/null $(FWX)/mem1.nib 2
	cd $(FWX) && AGENT_PORT=$(AGENT_PORT) REPLY_ID=$(if $(filter uros,$(XAPP)),15,25) PROF=prof PROF_AT=2 $(VX)/Vsimtop $(XRCE_CLK) $(if $(SFX),+flash) > sim.log; cat sim.log
	python3 prof.py $(FWX)/prof $(FWX)/freertos_swc1_$(XAPP)$(SFX).elf 12
	@grep -aq '^connected' $(FWX)/sim.log && grep -aqE 'reg=OK|pub=[1-9]' $(FWX)/sim.log
	@! grep -aE 'CORRUPT|FATAL|FLASH WRITE|failed|: error|agent lost|=NG| NG' $(FWX)/sim.log && echo '$(XAPP) TEST PASSED'

$(VX)/Vsimtop: $(RTL) simtop_udp.v bme280_model.v clk_wiz_0.v psram_model.v main_xrce.cpp enc_model.h
	mkdir -p $(VX)
	verilator --cc --exe --top-module simtop -O3 --x-assign fast -Wno-fatal -Wno-lint \
	  -Wno-style --Mdir $(VX) -CFLAGS -O2 $(abspath main_xrce.cpp) simtop_udp.v bme280_model.v clk_wiz_0.v psram_model.v $(RTL)
	$(MAKE) -C $(VX) -f Vsimtop.mk Vsimtop
.PHONY: run udp xrce uros bme
