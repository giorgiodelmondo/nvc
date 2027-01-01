// The type uwire is part of Verilog-2005 and a net of this type can have
// one driver for each bit
`begin_keywords "1364-2005"

module uwire1_sub (output o, input i);
   assign o = ~i;
endmodule

module uwire1;
   uwire a, b, d;
   uwire [3:0] c;
   reg         r = 0;

   assign b = 1'b1;
   assign c[1:0] = 2'b10;
   assign c[3:2] = 2'b01;

   uwire1_sub u (d, r);

   initial begin
      #1;
      if (a !== 1'bz || b !== 1'b1 || c !== 4'b0110 || d !== 1'b1)
        $display("FAILED %b %b %b %b", a, b, c, d);
      else
        $display("PASSED");
   end
endmodule

`end_keywords
