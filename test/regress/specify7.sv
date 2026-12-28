// Delays of module paths
`timescale 1ns/1ps

module buf1 (input a, output y);
   assign y = a;
   specify
      (a => y) = (2, 3);
   endspecify
endmodule

module gate1 (input a, b, output y);
   and g (y, a, b);
   specify
      (a => y) = 1.5;
      (b => y) = 4;
   endspecify
endmodule

module dff1 (input clk, d, output reg q);
   always @(posedge clk) q <= d;
   specify
      specparam tr = 1.25, tf = 2.5;
      (posedge clk => (q +: d)) = (tr, tf);
   endspecify
endmodule

module dff2 (clk, rst, d, q);
   input clk, rst;
   input [3:0] d;
   output [3:0] q;
   reg [3:0] q;
   always @(posedge clk or posedge rst)
      if (rst) q <= 0; else q <= d;
   wire [3:0] copy = q;
   specify
      (posedge clk *> (q +: d)) = 3;
      (posedge rst *> (q +: 4'b0)) = 1;
   endspecify
endmodule

module mux1 (input a, b, s, output y);
   assign y = s ? b : a;
   specify
      if (!s) (a => y) = 2;
      if (s) (b => y) = 5;
      ifnone (a => y) = 7;
      (s => y) = 3;
   endspecify
endmodule

module bits (input [3:0] a, input en, output [3:0] y);
   assign y = en ? a : 4'bz;
   specify
      (a => y) = 2;
      (en *> y) = (1, 2, 3, 4, 5, 6);
   endspecify
endmodule

module child (input a, output y);
   assign #1 y = ~a;
endmodule

module outer (input a, output y);
   child c (a, y);
   specify
      (a => y) = 6;
   endspecify
endmodule

module slice (input [1:0] a, output [1:0] y);
   assign y = a;
   specify
      (a[0] => y[0]) = 1;
      (a[1] => y[1]) = 9;
   endspecify
endmodule

module specify7;
   reg a = 0, b = 0, s = 0, clk = 0, rst = 0, en = 0;
   reg [3:0] d = 0;
   wire y1, y2, y5, y7, q1;
   wire [3:0] q2, y6;
   wire [1:0] y8;
   integer fails = 0;

   buf1  u1 (a, y1);
   gate1 u2 (a, b, y2);
   dff1  u3 (clk, d[0], q1);
   dff2  u4 (clk, rst, d, q2);
   mux1  u5 (a, b, s, y5);
   bits  u6 (d, en, y6);
   outer u7 (a, y7);
   slice u8 ({b, a}, y8);

   realtime t1, t2, t3, t5, t7, t80, t81, t4, t6;
   always @(y1) t1 = $realtime;
   always @(y2) t2 = $realtime;
   always @(q1) t3 = $realtime;
   always @(q2) t4 = $realtime;
   always @(y5) t5 = $realtime;
   always @(y6) t6 = $realtime;
   always @(y7) t7 = $realtime;
   always @(y8[0]) t80 = $realtime;
   always @(y8[1]) t81 = $realtime;

   task check(input [79:0] name, input realtime got, input realtime want);
      if (got != want) begin
         $display("FAILED %0s: %0.3f, expected %0.3f", name, got, want);
         fails = fails + 1;
      end
   endtask

   initial begin
      #20;
      a = 1;                    // 20
      #20;
      check("y1 rise", t1, 22);
      check("y5 a", t5, 22);
      check("y7", t7, 26);
      check("y8.0", t80, 21);
      b = 1;                    // 40
      #20;
      check("y2 b", t2, 44);
      check("y8.1", t81, 49);
      a = 0;                    // 60
      #20;
      check("y1 fall", t1, 63);
      check("y2 a", t2, 61.5);
      s = 1;                    // 80
      #20;
      check("y5 s", t5, 83);
      b = 0;                    // 100
      #20;
      check("y5 b", t5, 105);
      d = 4'b1011;              // 120
      #5 clk = 1;               // 125
      #15;
      check("q1 rise", t3, 126.25);
      check("q2", t4, 128);
      if (q2 !== 4'b1011) begin
         $display("FAILED q2 %b", q2);
         fails = fails + 1;
      end
      clk = 0; d = 4'b0000;     // 140
      #5 clk = 1;               // 145
      #15;
      check("q1 fall", t3, 147.5);
      d = 4'b1111; clk = 0;     // 160
      #5 clk = 1;               // 165
      #5 rst = 1;               // 170
      #10;
      check("q2 reset", t4, 171);
      en = 1;                   // 180, Z to 1
      #20;
      check("y6 on", t6, 184);
      en = 0;                   // 200, 1 to Z
      #20;
      check("y6 off", t6, 205);
      // Short pulses do not pass
      a = 1;                    // 220
      #1 a = 0;                 // 221
      #20;
      check("y1 pulse", t1, 63);
      check("y2 pulse", t2, 61.5);
      if (fails == 0) $display("PASSED");
      $finish;
   end
endmodule
