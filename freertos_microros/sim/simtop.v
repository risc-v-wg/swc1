// FreeRTOS test bench: real swc1 RTL (fpga_top) + QSPI PSRAM model on cs0.
// Prints UART output, pulses interrupt_0, sends 'U' to RX, ends on char 0x04.
module simtop(input clk, input rst_n);
/* verilator lint_off WIDTH */
wire sck, tx, rx2, tx2;
wire [2:0] ce_n;
wire [3:0] sio;
wire [2:0] rgb_led;
wire [5:0] gpio;
reg interrupt_0;
reg rx;

reg [31:0] cyc, pins, rxs;

fpga_top fpga_top (
	.clkin(clk), .rst_n(rst_n), .interrupt_0(interrupt_0),
	.sck(sck), .ce_n(ce_n), .sio(sio), .rx(rx), .tx(tx),
	.rgb_led(rgb_led), .gpio(gpio), .rx2(rx2), .tx2(tx2),
	.init_latency(2'd0), .init_qspicmd(1'b0),
	// Boot strap: run from address 0. It must be released once the CPU has started:
	// while it is high, pc_stage reloads the PC with the start address every instruction.
	.init_cpu_start(cyc < 20),
	.init_uart(2'd0));

psram_model psram (.sck(sck), .ce_n(ce_n[0]), .sio(sio), .rom(1'b0));

initial $readmemh("mem.nib", psram.ram);

integer maxcyc;
initial if (!$value$plusargs("maxcyc=%d", maxcyc)) maxcyc = 200000000;

wire stim = &fpga_top.interrupter.int_enable[1:0] & fpga_top.csr_meie;  // firmware is ready

// Aim interrupt_0 at ecall instructions: when the fetch of an ecall starts, pulse the pin
// aim clocks later. aim sweeps over the end of the fetch and the execution, so that some
// pulses hit the clock in which the ecall itself is taken.
wire [20:0] pn = { fpga_top.pc_data[19:0], 1'b0 };
wire fetch_ecall = fpga_top.i_read_req & (fpga_top.pc_data < 32'h0010_0000) &
	({ psram.ram[pn+7], psram.ram[pn+6], psram.ram[pn+5], psram.ram[pn+4],
	   psram.ram[pn+3], psram.ram[pn+2], psram.ram[pn+1], psram.ram[pn+0] } == 32'h0000_0073);
reg [31:0] aim, dly;
localparam SPACING = 400000;   // far more than one ISR, so that pulses never merge

// external stimulus: pin pulse aimed at an ecall (at least SPACING clk apart); UART frame every 1,234,567 clk
localparam BITCLK = 434;
wire [9:0] frame = { 1'b1, 8'h55, 1'b0 };
reg [31:0] pcnt, rcnt;
wire [31:0] rbit = rcnt / BITCLK;

// trap cost: clocks from taking a trap to mret, [0] ecall [1] timer [2] external
reg [31:0] tn[0:2], tmax[0:2], t0;
reg [63:0] tsum[0:2];
reg [1:0] tk;
integer k;
initial for (k = 0; k < 3; k = k + 1) begin tn[k] = 0; tmax[k] = 0; tsum[k] = 0; end
wire mret = fpga_top.cpu_top.cmd_mret & fpga_top.cpu_top.cpu_stat_pc;
wire trap = fpga_top.cpu_top.execution.csr_array.m_interrupt;
always @ (posedge clk) begin
	if (trap) begin
		t0 <= cyc;
		tk <= fpga_top.cpu_top.execution.csr_array.int_ext_in_pc_state ? 2'd2 :
		      fpga_top.cpu_top.execution.csr_array.interrupts_in_pc_state ? 2'd1 : 2'd0;
	end
	else if (mret) begin
		tn[tk] <= tn[tk] + 1;
		tsum[tk] <= tsum[tk] + (cyc - t0);
		if (cyc - t0 > tmax[tk]) tmax[tk] <= cyc - t0;
	end
end
// ecall and interrupt in the same PC state: the corner case fixed in swc1 39085ba
reg [31:0] both;
initial both = 0;
always @ (posedge clk)
	if (fpga_top.cpu_top.cmd_ecall_ex & fpga_top.cpu_top.execution.csr_array.interrupts_in_pc_state) both <= both + 1;

always @ (posedge clk or negedge rst_n) begin
	if (~rst_n) begin
		cyc <= 0; pins <= 0; rxs <= 0; pcnt <= 0; rcnt <= 32'd100000; aim <= 32'd112; dly <= 0;
		interrupt_0 <= 0; rx <= 1;
	end
	else begin
		cyc <= cyc + 1;
		if (pcnt != SPACING) pcnt <= pcnt + 1;
		if (dly != 0) dly <= dly - 1;
		if (fetch_ecall & stim & (pcnt == SPACING) & (dly == 0)) begin
			dly <= aim;
			aim <= (aim == 32'd132) ? 32'd112 : aim + 1;
		end
		interrupt_0 <= (dly == 1) & stim;
		if (dly == 1 && stim) begin
			pins <= pins + 1;
			pcnt <= 0;
		end
		rcnt <= (rcnt == 1234566) ? 0 : rcnt + 1;
		rx <= (rbit < 10 && stim) ? frame[rbit] : 1'b1;
		if (rcnt == 1 && stim) rxs <= rxs + 1;
		if (fpga_top.uart_io_we) begin
			if (fpga_top.uart_io_char == 8'h04) begin
				$display("[sim] clk=%0d pin pulses=%0d rx frames=%0d", cyc, pins, rxs);
				for (k = 0; k < 3; k = k + 1)
					$display("[sim] trap %0d (0:ecall 1:tick 2:ext) n=%0d avg=%0d max=%0d clk", k, tn[k], tsum[k] / (tn[k] ? tn[k] : 1), tmax[k]);
				$display("[sim] ecall+interrupt collisions=%0d", both);
				$finish;
			end
			$write("%c", fpga_top.uart_io_char);
			if (fpga_top.uart_io_char == 8'h0a) $fflush(32'h80000001);
		end
		if (cyc == maxcyc) begin
			$display("\n[sim] TIMEOUT pc=%h", fpga_top.pc_data);
			$finish;
		end
	end
end
endmodule
