// Numbers whose size is a macro and spaces around macro arguments
`define W 48
`define V (8)
`define K 16 // comment
`define NN(x) x
`define E `W
`define T(N, v , w) logic [3:0] v; bit N``_x; \
   initial begin : N v = w; N``_x = 1; end : N
`define S(a) `"a`"
`ifndef VV
`define TOP macro12
`endif
`define PATH      `TOP.u

module sub;
  logic [7:0] x = 8'h_a5;
endmodule

module macro12;
  sub u();
  localparam [`W-1:0] A = `W'h0001_2344_0000;
  wire [15:0] b = `K'hbeef;
  wire [47:0] c = `E'd5, d = `NN(7)'b101;
  wire [7:0] e = `V'(300);
  `T (ONE , cnt  , 4'd5 )
  `T(TWO, \esc+1 , 3)
  initial begin
    #1;
    if (A !== 48'h000123440000 || b !== 16'hbeef || c !== 5 || d !== 5
        || e !== 8'h2c) $fatal(1, "numbers");
    if (cnt !== 5 || !ONE_x || \esc+1 !== 3 || !TWO_x) $fatal(1, "names");
    if (`S( p q  ) != "p q") $fatal(1, "string [%s]", `S( p q  ));
    if (`PATH.x !== 8'ha5 || 16'b_1010 !== 10) $fatal(1, "underscore");
    $display("PASSED");
  end
endmodule
