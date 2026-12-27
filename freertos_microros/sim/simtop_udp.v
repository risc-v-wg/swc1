// swc1 RTL + PSRAM model; the PmodNIC100 pins go to the C++ model in main_udp.cpp
module simtop(input clk, input rst_n, input miso, input bme, output spi_sck, output spi_csn, output spi_mosi,
	// for the profiler in main_xrce.cpp
	output [31:0] i_adr, output i_req, output [31:0] d_radr, output d_rreq, output d_rdone,
	output [31:0] d_wadr, output d_wreq, output d_wdone);
/* verilator lint_off WIDTH */
wire sck, tx, rx2, tx2;
wire [2:0] ce_n;
wire [3:0] sio;
wire [2:0] rgb_led;
wire [5:0] gpio;
reg [31:0] cyc;

fpga_top fpga_top (
	.clkin(clk), .rst_n(rst_n), .interrupt_0(1'b0),
	.sck(sck), .ce_n(ce_n), .sio(sio), .rx(1'b1), .tx(tx),
	.rgb_led(rgb_led), .gpio(gpio), .rx2(rx2), .tx2(tx2),
	.init_latency(2'd0),
	.init_qspicmd(miso),        // boot strap at reset, SPI MISO afterwards
	.init_cpu_start(cyc < 20),
	.init_uart(2'd0));
assign i_adr = fpga_top.i_read_adr;
assign i_req = fpga_top.i_read_req;
assign d_radr = fpga_top.d_read_adr;
assign d_rreq = fpga_top.d_read_req;
assign d_rdone = fpga_top.read_valid;
assign d_wadr = fpga_top.d_write_adr;
assign d_wreq = fpga_top.d_write_req;
assign d_wdone = fpga_top.write_finish;
// BME280 with pull-ups: SCL = GPIO[1], SDA = GPIO[2]. bme = 0: not connected
wire sda_low;
pullup (gpio[1]);
pullup (gpio[2]);
assign gpio[2] = sda_low ? 1'b0 : 1'bz;
bme280_model bme280 (.clk(clk), .present(bme), .scl_i(gpio[1]), .sda_i(gpio[2]), .sda_low(sda_low));
assign spi_sck = rgb_led[0];
assign spi_csn = rgb_led[1];
assign spi_mosi = rgb_led[2];

// +flash: cs0 is a flash (read only) and cs1 the PSRAM, with random data at power on
reg flash;
psram_model psram (.sck(sck), .ce_n(ce_n[0]), .sio(sio), .rom(flash));
psram_model psram1 (.sck(sck), .ce_n(ce_n[1] | ~flash), .sio(sio), .rom(1'b0));
initial begin
	flash = $test$plusargs("flash");
	$readmemh("mem.nib", psram.ram);
	if (flash) $readmemh("mem1.nib", psram1.ram);
end

always @ (posedge clk or negedge rst_n) begin
	if (~rst_n) cyc <= 0;
	else begin
		cyc <= cyc + 1;
		if (fpga_top.uart_io_we) begin
			if (fpga_top.uart_io_char == 8'h04) $finish;
			$write("%c", fpga_top.uart_io_char);
			if (fpga_top.uart_io_char == 8'h0a) $fflush(32'h80000001);
		end
	end
end
endmodule
