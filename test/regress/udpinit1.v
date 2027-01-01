// Initial value and end label of a primitive, and delays which are variables
`timescale 1ns/1ns
primitive latch_p(output reg q = 1'b1, input d, en);
  table
    0 1 : ? : 0;
    1 1 : ? : 1;
    ? 0 : ? : -;
  endtable
endprimitive : latch_p

primitive inv_p(output o, input a);
  table
    0 : 1;
    1 : 0;
  endtable
endprimitive

module udpinit1;
  reg d, en, a, ok;
  integer rise, fall;
  real r;
  wire q, x, y;

  latch_p u0(q, d, en);
  inv_p #(rise) u1(x, a);
  inv_p #(r, fall) u2(y, a);

  initial begin
    ok = 1; d = 0; en = 0; a = 1;
    rise = 3; fall = 6; r = 1.6;
    #1 if (q !== 1'b1) ok = 0;
    en = 1;
    #1 if (q !== 1'b0) ok = 0;
    #20 a = 0;
    #1 if (x !== 1'b0 || y !== 1'b0) ok = 0;
    #1 if (x !== 1'b0 || y !== 1'b1) ok = 0;
    #1 if (x !== 1'b1) ok = 0;
    rise = 5; a = 1;
    #4 if (x !== 1'b1 || y !== 1'b1) ok = 0;
    #1 if (x !== 1'b0 || y !== 1'b1) ok = 0;
    #1 if (y !== 1'b0) ok = 0;
    if (ok) $display("PASSED");
    else $display("FAILED");
  end
endmodule
