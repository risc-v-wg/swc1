// BME280 on I2C (address 0x76) as far as the driver uses it. Calibration values and first
// temperature are the example of the Bosch data sheet: raw 519888 -> 25.08 degC. Every burst read
// from 0xF7 raises the raw value by 1600 (0.5 degC). Unknown registers read 0xFF.
module bme280_model(input clk, input present, input scl_i, input sda_i, output sda_low);
reg [2:0] scl_d = 7, sda_d = 7;
reg [3:0] n = 0;                // SCL rises in this byte
reg [7:0] sh = 0, ptr = 0;
reg active = 0, addr = 0, first = 0, rd = 0, low = 0, ack = 0;
reg [19:0] t = 20'd519888;
assign sda_low = low & present;
wire scl = scl_d[1], sda = sda_d[1];
wire rise = scl_d[2:1] == 2'b01, fall = scl_d[2:1] == 2'b10;

function [7:0] cal(input [7:0] a);
	case (a)                    // T1..T3, P1..P9, H1..H6
	8'h88: cal = 8'h70; 8'h89: cal = 8'h6B; 8'h8A: cal = 8'h43; 8'h8B: cal = 8'h67; 8'h8C: cal = 8'h18; 8'h8D: cal = 8'hFC;
	8'h8E: cal = 8'h7D; 8'h8F: cal = 8'h8E; 8'h90: cal = 8'h43; 8'h91: cal = 8'hD6; 8'h92: cal = 8'hD0; 8'h93: cal = 8'h0B;
	8'h94: cal = 8'h27; 8'h95: cal = 8'h0B; 8'h96: cal = 8'h8C; 8'h97: cal = 8'h00; 8'h98: cal = 8'hF9; 8'h99: cal = 8'hFF;
	8'h9A: cal = 8'h8C; 8'h9B: cal = 8'h3C; 8'h9C: cal = 8'hF8; 8'h9D: cal = 8'hC6; 8'h9E: cal = 8'h70; 8'h9F: cal = 8'h17;
	8'hA1: cal = 8'h4B; 8'hE1: cal = 8'h6A; 8'hE2: cal = 8'h01; 8'hE3: cal = 8'h00; 8'hE4: cal = 8'h13; 8'hE5: cal = 8'h29;
	8'hE6: cal = 8'h03; 8'hE7: cal = 8'h1E; 8'hD0: cal = 8'h60;
	8'hF7: cal = 8'h65; 8'hF8: cal = 8'h5A; 8'hF9: cal = 8'hC0;
	8'hFA: cal = t[19:12]; 8'hFB: cal = t[11:4]; 8'hFC: cal = { t[3:0], 4'd0 };
	8'hFD: cal = 8'h70; 8'hFE: cal = 8'h00;
	default: cal = 8'hFF;
	endcase
endfunction
wire [7:0] q = cal(ptr);

always @ (posedge clk) begin
	scl_d <= { scl_d[1:0], scl_i };
	sda_d <= { sda_d[1:0], sda_i };
	if (scl_d[2] & scl & (sda_d[2:1] == 2'b10)) begin          // START
		active <= 1; addr <= 1; rd <= 0; n <= 0; low <= 0;
	end
	else if (scl_d[2] & scl & (sda_d[2:1] == 2'b01)) begin     // STOP
		active <= 0; low <= 0;
	end
	else if (active & rise) begin
		n <= n + 4'd1;
		if (n < 8) sh <= { sh[6:0], sda };
		else ack <= ~sda;
	end
	else if (active & fall) begin
		if (n == 8) begin                                      // the ACK bit comes next
			low <= 0;
			if (addr) begin
				if (sh[7:1] == 7'h76) low <= 1; else active <= 0;
			end
			else if (~rd) low <= 1;
			if (~addr & rd) begin
				if (ptr == 8'hFC) t <= t + 20'd1600;
				ptr <= ptr + 8'd1;
			end
		end
		else if (n == 9) begin
			n <= 0; addr <= 0; low <= 0;
			if (addr) begin
				rd <= sh[0]; first <= 1;
				if (sh[0]) low <= ~q[7];
			end
			else if (rd) begin
				if (ack) low <= ~q[7]; else active <= 0;
			end
			else begin
				if (first) ptr <= sh;
				first <= 0;
			end
		end
		else if (rd & ~addr & (n != 0)) low <= ~q[7 - n[2:0]];
	end
end
endmodule
