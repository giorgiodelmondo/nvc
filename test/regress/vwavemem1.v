module vwavemem1;
  reg [7:0] m [0:3];
  reg [3:0] d [5:4];
  reg       b [1:0];
  integer   n [0:1];
  wire [1:0] w [0:1];
  reg [7:0] plain;

  assign w[0] = 2'b01;
  assign w[1] = 2'b10;

  initial begin
    m[0] = 8'h00;
    m[1] = 8'h11;
    d[5] = 4'h5;
    b[0] = 1'b1;
    n[1] = 42;
    plain = 8'hff;
    #1 m[2] = 8'h22;
    #1 m[2] = 8'h23;
    d[4] = 4'h4;
    #1 m[3] = 8'h33;
    b[1] = 1'b0;
    $display("PASSED");
  end
endmodule
