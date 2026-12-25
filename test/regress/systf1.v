// System task arguments must be read from the instance and the scope in
// which the call is executed

module systf1_sub (input [7:0] x);
  reg [7:0] r;

  initial begin
    r = x;
    #1 r = x + 1;
    $display("%h %h", x, r);
  end

  task show;
    input [7:0] a;
    $display("show %h %h", a, r);
  endtask
endmodule

module systf1;
  reg [7:0] o = 8'h12;
  reg [31:0] s;
  integer i;

  systf1_sub u1 (8'h33);
  systf1_sub u2 (8'h44);

  genvar g;
  generate
    for (g = 0; g < 2; g = g + 1) begin : gen
      reg [7:0] in;
      initial begin
        in = 3 + g;
        #(2 + g) $display("%h %h", o, in);
      end
    end
  endgenerate

  initial begin
    #4;
    u1.show(5);
    u2.show(6);
    $display("%h %h", u1.r, u2.r);
    i = 0;
    // More arguments than can be passed in registers
    $display("%0d %0d %0d %0d %0d %0d %0d %0d %0d %0d %0d %0d %0d %0d %0d",
             i+1, i+2, i+3, i+4, i+5, i+6, i+7, i+8, i+9, i+10, i+11, i+12,
             i+13, i+14, i+15,
             " %0d %0d %0d %0d %0d %0d %0.1f %0d %0d %0h %0d %0d %0d",
             i+16, i+17, i+18, i+19, i+20, i+21, i+0.5, i+22, i,
             {o, 64'd1}, i+23, i+24, i+25);
  end
endmodule
