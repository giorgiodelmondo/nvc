// Units whose names differ only in the case of the letters
package pk;
  localparam int P = 1;
endpackage

package PK;
  localparam int P = 2;
endpackage

module sub(output [7:0] y);
  assign y = 8'h10 + pk::P;
endmodule

module SUB(output [7:0] y);
  assign y = 8'h20 + PK::P;
endmodule

module Sub #(parameter N = 0) (output [7:0] y);
  wire [7:0] a;
  SUB u(a);
  assign y = a + N;
endmodule

primitive pr(o, i);
  output o; input i;
  table 0 : 1; 1 : 0; endtable
endprimitive

module PR(output o, input i);
  assign o = i;
endmodule

module namecase1;
  wire [7:0] a, b, c;
  wire d, e;
  sub u1(a);
  SUB u2(b);
  Sub #(.N(3)) u3(c);
  pr u4(d, 1'b0);
  PR u5(e, 1'b0);

  initial begin
    #1;
    $display("%h %h %h %b %b", a, b, c, d, e);
    if (a === 8'h11 && b === 8'h22 && c === 8'h25 && d === 1 && e === 0)
      $display("PASSED");
    else
      $display("FAILED");
  end
endmodule
