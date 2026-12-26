`timescale 1ns/1ns

module tclcond3;
  reg \a+b = 0;
  reg [3:0] \x[1] = 5;
  reg \odd( = 0;
  reg \both\ = 0;

  sub \u.1 ();

  initial begin
    #1 \a+b = 1;
    #1 \x[1] = 6;
    #1 \odd( = 1;
    #1 \both\ = 1;
  end
endmodule

module sub;
  reg \z! = 0;
  initial #5 \z! = 1;
endmodule
