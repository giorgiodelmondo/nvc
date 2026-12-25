`timescale 1ns/1ns

module tclmem2;
  reg [7:0] m [0:3];
  reg [3:0] d [5:2];
  wire [1:0] w [0:1];
  reg [7:0] r;
  real x = 0.5;

  assign w[0] = 2'b01;

  initial begin
    m[1] = 8'h11;
    #5 $display("%h %h %h %h", m[0], m[1], m[2], m[3]);
    m[2] = 8'h99;
  end
endmodule
