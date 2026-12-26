// Division of two-state values by zero is X
module vdiv5;
  bit [15:0]        a = 5, z = 0;
  bit [47:0]        w = 9, wz = 0;
  bit [63:0]        d = 9, dz = 0;
  int               i = -7, iz = 0, n = -1;
  logic [15:0]      q;
  logic [47:0]      qw;
  logic [63:0]      qd;
  logic [31:0]      qi;
  bit [15:0]        t;

  task automatic check(int line, logic [63:0] got, logic [63:0] want);
    if (got !== want) begin
      $display("FAILED: line %0d: got %h but expected %h", line, got, want);
      $finish;
    end
  endtask

  initial begin
    q = a / z;
    check(`__LINE__, q, 16'hx);
    q = a % z;
    check(`__LINE__, q, 16'hx);
    qw = w % wz;
    check(`__LINE__, qw, 48'hx);
    qd = d / dz;
    check(`__LINE__, qd, 64'hx);
    qi = i / iz;
    check(`__LINE__, qi, 32'hx);
    qi = iz ** n;
    check(`__LINE__, qi, 32'hx);
    if (a / z) begin
      $display("FAILED: X is taken as true");
      $finish;
    end
    t = a / z;
    check(`__LINE__, t, 0);
    i = i / 0;
    check(`__LINE__, i, 0);
    i = -7;
    i /= 2;
    check(`__LINE__, {i}, 32'hfffffffd);
    i %= iz;
    check(`__LINE__, i, 0);
    q = a / 2;
    check(`__LINE__, q, 2);
    qd = d % 4;
    check(`__LINE__, qd, 1);
    $display("PASSED");
    $finish;
  end
endmodule
