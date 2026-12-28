// Default net types and net types of ports
`default_nettype tri1
module n2_ansi (input a, inout b, output c, output [1:0] d);
   assign d = {a, b};
endmodule

module n2_old (a, b);
   input a;
   output [1:0] b;
   assign implied = 1'bz;
   assign b = {a, implied};
endmodule

`default_nettype wand
module n2_wand (output y);
   assign w = 1'b1;
   assign w = 1'b0;
   assign y = w;
endmodule

`default_nettype none
module n2_kinds (a, b, c, d, e);
   input tri1 a;
   input tri0 b;
   input c, d;
   wire c;
   tri1 d;
   output wire [2:0] e;
   assign e = {a, b, d};
endmodule

module n2_none (input wire a, b, output wire y);
   assign y = a & b;
endmodule

`default_nettype wire
module nettype2;
   wire b, c, y1, y3;
   wire [1:0] d, y;
   wire [2:0] e;
   n2_ansi u1 ( , b, c, d);
   n2_old u2 ( , y);
   n2_wand u3 (y1);
   n2_kinds u4 ( , , 1'b1, , e);
   initial begin
      #1;
      if (b === 1 && c === 1 && d === 2'b11 && y === 2'b11
          && y1 === 0 && e === 3'b101)
         $display("PASSED");
      else
         $display("FAILED %b %b %b %b %b %b", b, c, d, y, y1, e);
   end
endmodule
