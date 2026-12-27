// PLL bypass for simulation (scratch RAM clock = CPU clock)
module clk_wiz_0(output clk_out1, output clk_out2, input reset, output locked, input clk_in1);
assign locked = 1'b1;
assign clk_out1 = clk_in1;
assign clk_out2 = clk_in1;
endmodule
