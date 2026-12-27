module ref4; logic [31:0] l4; task automatic inc(ref int x); x++; endtask initial inc(l4); endmodule
