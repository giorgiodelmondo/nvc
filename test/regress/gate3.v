// Delays, strengths and several outputs of gates, IEEE 1800-2023 sections
// 28.5 and 28.16
`timescale 1ns/1ps
module gate3;
  parameter T = 3;
  localparam real R = 0.5004;

  reg        a = 1, b = 0, i = 0;
  reg [3:0]  v = 4'b0011;
  wire [2:0] w;
  wire       c, k, m, p, o1, o2, o3, n1, n2;
  wire [3:0] x, y;
  wire [1:0] s;
  integer    errors = 0;

  assign #4 {w, c} = v;
  and #(2, 5) ga [3:0] (x, v, a);
  not #T gn [3:0] (y, v);
  buf #R (k, a);
  buf #(1:2:3) (m, a);
  xor #(2) x1 (s[0], a, b), x2 (s[1], b, b);
  bufif0 (weak0, weak1) #(1, 2, 3) (p, a, b);
  assign (strong0, strong1) #6 p = 1'b0;
  buf (o1, o2, o3, i);
  not #1 gm (n1, n2, i);

  task check(input [21:0] value);
    if ({w, c, x, y, k, m, s, p, o1, o2, o3, n1, n2} !== value) begin
      $display("FAILED at %t: %b, expected %b", $realtime,
               {w, c, x, y, k, m, s, p, o1, o2, o3, n1, n2}, value);
      errors = errors + 1;
    end
  endtask

  initial begin
    #0.4 check(22'bxxxx_xxxx_xxxx_xx_xx_x_000_xx);
    #0.2 check(22'bxxxx_xxxx_xxxx_1x_xx_x_000_xx);   // 0.6
    #1.6 check(22'bxxxx_xx11_xxxx_11_01_x_000_11);   // 2.2
    #1   check(22'bxxxx_xx11_1100_11_01_x_000_11);   // 3.2
    #1   check(22'b0011_xx11_1100_11_01_x_000_11);   // 4.2
    #1   check(22'b0011_0011_1100_11_01_x_000_11);   // 5.2
    #1   check(22'b0011_0011_1100_11_01_0_000_11);   // 6.2
    #3.8 v = 4'b1100;                                // 10
    i = 1;
    #0.5 check(22'b0011_0011_1100_11_01_0_111_11);
    #1   check(22'b0011_0011_1100_11_01_0_111_00);   // 11.5
    #1   check(22'b0011_1111_1100_11_01_0_111_00);   // 12.5
    #1   check(22'b0011_1111_0011_11_01_0_111_00);   // 13.5
    #1   check(22'b1100_1111_0011_11_01_0_111_00);   // 14.5
    #1   check(22'b1100_1100_0011_11_01_0_111_00);   // 15.5
    #4.5 v = 4'b0110;                                // 20
    #1   v = 4'b0111;                                // 21
    a = 0;
    #0.6 check(22'b1100_1100_0011_01_01_0_111_00);   // 21.6
    // The outputs that do not change again keep the time of the first event
    #1.6 check(22'b1100_1100_1001_00_00_0_111_00);   // 23.2
  end

  // The time of each event on part of the outputs
  initial begin
    #22;
    @(w) if ($realtime != 24.0 || w !== 3'b011) begin
      $display("FAILED w=%b at %t", w, $realtime);
      errors = errors + 1;
    end
    @(c) if ($realtime != 25.0 || c !== 1'b1) begin
      $display("FAILED c=%b at %t", c, $realtime);
      errors = errors + 1;
    end
    #0.5 if (x !== 4'b0100) begin
      $display("FAILED x=%b", x);
      errors = errors + 1;
    end
    #1 if (x !== 4'b0000 || y !== 4'b1000) begin
      $display("FAILED x=%b y=%b", x, y);
      errors = errors + 1;
    end
    if (errors == 0)
      $display("PASSED");
  end
endmodule
