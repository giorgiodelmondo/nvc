`timescale 1ps/1ps
module intra5; logic [3:0] q, x; logic clk;
 always_comb q = @(posedge clk) x;
 function int f(); int y; y = @(clk) 1; return y; endfunction
 function int g(); int y; y = #1 1; return y; endfunction
 always_ff @(posedge clk) x <= @(negedge clk) q;
 function int h(); int y; #1 y = 1; return y; endfunction
 function int k(); int y; @(clk) y = 1; return y; endfunction
endmodule
