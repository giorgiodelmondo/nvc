// Ports without a net type are accepted with --relaxed
`default_nettype none
module nettype3_sub (input a, output [1:0] y, input b);
   assign y = {a, b};
endmodule

module nettype3;
   reg a = 1, b = 0;
   wire [1:0] y;
   nettype3_sub u (a, y, b);
   initial #1 if (y === 2'b10) $display("PASSED"); else $display("FAILED %b", y);
endmodule
