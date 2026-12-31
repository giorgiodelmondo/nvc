// Name of a macro which is made of several parts
`define pack_lo_s(x) x[3:0]
`define pack_hi_s(x) x[7:4]
`define show(name) $display(`"name %h`", `pack_``name``_s(v))
`define value_a 1
`define value_b `value_a + 1
`define sum(x, y) (`value_``x + `value_``y)
module pp10;
   logic [7:0] v = 8'ha5;
   initial begin
      `show(lo);
      `show( hi );
      $display("%0d", `sum(a, b));
   end
endmodule
