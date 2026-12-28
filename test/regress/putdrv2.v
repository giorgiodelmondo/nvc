module putdrv2_sub (input a, input b, output o, output [3:0] v);
   assign o = a & b;
   assign v = {a, b, a & b, 1'b0};
endmodule
