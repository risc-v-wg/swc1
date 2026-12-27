// 1MB QSPI PSRAM: EBh quad read (6 wait clocks), 38h quad write.
// Samples on SCK rise, drives on SCK fall, as in the device data sheets.
// rom = 1: a flash, which ignores 38h (EBh has the same timing there).
// (swc1/qspi_mem/qspi_psram_model.v does not match the current qspi_if timing.)
module psram_model(input sck, input ce_n, inout [3:0] sio, input rom);
localparam WAIT = 6;
reg [3:0] ram[0:2097151];      // {byte address, high nibble}
reg [5:0] n;                   // SCK rises since CE# fell (saturates)
reg [7:0] cmd;
reg [20:0] ptr;                // counts nibbles, high nibble first
reg [3:0] q;
reg oe;

wire rd = (cmd == 8'hEB);
wire wr = (cmd == 8'h38);
wire [20:0] cell_adr = { ptr[20:1], ~ptr[0] };
assign sio = oe ? q : 4'hz;

always @ (posedge sck or posedge ce_n) begin
	if (ce_n) begin
		n <= 6'd0;
	end
	else begin
		if (n != 6'd63) n <= n + 6'd1;
		if (n < 8) cmd <= { cmd[6:0], sio[0] };
		else if (n < 14) ptr <= (n == 13) ? { ptr[15:0], sio, 1'b0 } : { 1'b0, ptr[15:0], sio };
		else if (wr) begin
			if (~rom) ram[cell_adr] <= sio;
			else if (n == 14) $display("[sim] FLASH WRITE at %h", ptr[20:1]);
			ptr <= ptr + 21'd1;
		end
		else if (rd & (n >= 14 + WAIT)) ptr <= ptr + 21'd1;
	end
end

always @ (negedge sck or posedge ce_n) begin
	if (ce_n) oe <= 1'b0;
	else if (rd & (n >= 14 + WAIT)) begin
		oe <= 1'b1;
		q <= ram[cell_adr];
	end
end
endmodule
