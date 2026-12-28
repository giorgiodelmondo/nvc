// Delays on instances of primitives, IEEE 1800-2023 section 29.8
`timescale 1ns/1ps
primitive udp5_or (y, a, b);
  output y;
  input a, b;
  table
    0 0 : 0;
    1 ? : 1;
    ? 1 : 1;
  endtable
endprimitive

primitive udp5_ff (q, c, d);
  output q;
  reg q;
  input c, d;
  table
    (01) 0 : ? : 0;
    (01) 1 : ? : 1;
    (?0) ? : ? : -;
    ?    * : ? : -;
  endtable
endprimitive

module udp5_param (y);
  output [31:0] y;
  parameter P = 7;
  assign y = P;
endmodule

module udp5;
  parameter real D = 1.5;

  reg        a = 0, b = 0;
  reg [3:0]  v = 0;
  wire       y, z, r, q, t;
  wire [3:0] w;
  wire [31:0] p;
  integer    errors = 0;

  udp5_or #(3, 5) u1 (y, a, b);
  udp5_or #(D) (z, a, b);
  udp5_or #D u3 (r, a, b);
  udp5_or #2 u4 (t, a, b), u5 [3:0] (w, v, b);
  udp5_ff #(1:2:3) u6 (q, a, 1'b1);
  udp5_param #(9) u7 (p);

  task check(input [8:0] value);
    if ({y, z, r, q, t, w} !== value) begin
      $display("FAILED at %t: %b, expected %b", $realtime,
               {y, z, r, q, t, w}, value);
      errors = errors + 1;
    end
  endtask

  initial begin
    #1.4 check(9'bxxxxx_xxxx);
    #0.2 check(9'bx00xx_xxxx);     // 1.6
    #0.5 check(9'bx00x0_0000);     // 2.1
    #2.8 check(9'bx00x0_0000);     // 4.9
    #0.2 check(9'b000x0_0000);     // 5.1
    #4.9 a = 1; v = 5;             // 10
    #1.4 check(9'b000x0_0000);
    #0.2 check(9'b011x0_0000);     // 11.6
    #0.5 check(9'b01111_0101);     // 12.1
    #0.8 check(9'b01111_0101);     // 12.9
    #0.2 check(9'b11111_0101);     // 13.1
    #6.9 a = 0;                    // 20
    #1.6 check(9'b10011_0101);
    #3.3 check(9'b10010_0101);     // 24.9
    #0.2 check(9'b00010_0101);     // 25.1
    #4.9 a = 1;                    // 30
    #1 a = 0;                      // Shorter than the delay
    #20 check(9'b00010_0101);

    if (p !== 9) begin
      $display("FAILED p=%0d", p);
      errors = errors + 1;
    end

    if (errors == 0)
      $display("PASSED");
  end
endmodule
