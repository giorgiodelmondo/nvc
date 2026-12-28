// More kinds of drivers and delays of module paths
`timescale 1ns/1ps

primitive udp_dff (q, d, clk, notifier);
   output q; reg q;
   input d, clk, notifier;
   table
      0 (01) ? : ? : 0;
      1 (01) ? : ? : 1;
      ? (?0) ? : ? : -;
      * ?    ? : ? : -;
      ? ?    * : ? : x;
   endtable
endprimitive

// A flip flop as in the libraries of gates
module cell_dff (input D, CK, output Q, QN);
   reg notifier;
   wire q0;
   udp_dff (q0, D, CK, notifier);
   buf (Q, q0);
   not (QN, q0);
   specify
      (posedge CK => (Q +: D)) = (1.1, 1.2);
      (posedge CK => (QN -: D)) = (1.3, 1.4);
      $setuphold(posedge CK, D, 0.5, 0.5, notifier);
   endspecify
endmodule

module direct_udp (input d, clk, output q);
   reg notifier;
   udp_dff u (q, d, clk, notifier);
   specify
      (posedge clk => (q : d)) = 2;
   endspecify
endmodule

module twelve (input a, en, output y);
   bufif1 (y, a, en);
   specify
      (a, en *> y) = (1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12);
   endspecify
endmodule

module cat #(parameter W = 2, parameter real T = 3.5)
            (input [W-1:0] a, output [W-1:0] y, output logic z);
   wire w;
   assign {z, y[1], y[0]} = {^a, a[1], a[0]};
   specify
      specparam tx = T;
      (a[W-1:0] => y[W-1:0]) = tx;
      (a *> z) = (2:3:4);
   endspecify
endmodule

module decl (a, y);
   input a;
   output y;
   wire y = a;
   specify (a => y) = 2; endspecify
endmodule

module mos (input a, en, output y);
   nmos (y, a, en);
   specify (a, en *> y) = 3; endspecify
endmodule

module delays (input a, b, output y, z);
   assign #5 y = a;     // The longer delay is used
   assign #1 z = b;
   specify
      (a => y) = 3;
      (b => z) = 3;
   endspecify
endmodule

module always_out (input a, b, output logic y);
   always_comb y = a & b;
   specify
      (a => y) = 2;
      (b => y) = 6;
   endspecify
endmodule

// Two different paths to the same variable
module two_reg (clk, rst, q);
   input clk, rst;
   output q;
   reg q;
   initial q = 0;
   always @(posedge clk, negedge rst) if (!rst) q <= 0; else q <= ~q;
   specify
      (posedge clk => (q +: q)) = 3;
      (negedge rst => (q +: 1'b0)) = 4;
   endspecify
endmodule

module specify8;
   reg d = 0, clk = 0, a = 0, en = 0, b = 0, rst = 1;
   reg [1:0] v = 0;
   wire q, qn, qd, y12, yd, ym, y5, y1, z, yc, q2;
   wire [1:0] yv;
   integer fails = 0;

   cell_dff u1 (d, clk, q, qn);
   direct_udp u2 (d, clk, qd);
   twelve u3 (a, en, y12);
   cat #(.T(2.5)) u4 (v, yv, z);
   decl u5 (a, yd);
   mos u6 (a, en, ym);
   delays u7 (a, a, y5, y1);
   always_out u8 (a, b, yc);
   two_reg u9 (clk, rst, q2);

   realtime tq, tqn, tqd, t12, tv, tz, td, tm, t5, t1, tc, t2;
   always @(q) tq = $realtime;
   always @(qn) tqn = $realtime;
   always @(qd) tqd = $realtime;
   always @(y12) t12 = $realtime;
   always @(yv) tv = $realtime;
   always @(z) tz = $realtime;
   always @(yd) td = $realtime;
   always @(ym) tm = $realtime;
   always @(y5) t5 = $realtime;
   always @(y1) t1 = $realtime;
   always @(yc) tc = $realtime;
   always @(q2) t2 = $realtime;

   task check(input [79:0] name, input realtime got, input realtime want);
      if (got != want) begin
         $display("FAILED %0s: %0.3f, expected %0.3f", name, got, want);
         fails = fails + 1;
      end
   endtask

   initial begin
      #20 d = 1;
      #20 clk = 1;        // 40
      #20;
      check("Q", tq, 41.1);
      check("QN", tqn, 41.4);
      check("udp", tqd, 42);
      check("q2", t2, 43);
      clk = 0; d = 0;     // 60
      #20 clk = 1;        // 80
      #20;
      check("Q", tq, 81.2);
      check("QN", tqn, 81.3);
      clk = 0; #20 clk = 1; #20;   // 120
      check("q2", t2, 123);
      rst = 0;            // 140
      #20;
      check("q2 rst", t2, 144);
      en = 1;             // 160: Z to 0
      #20;
      check("Z0", t12, 166);
      check("mos on", tm, 163);
      a = 1;              // 180: 0 to 1
      #20;
      check("01", t12, 181);
      check("decl", td, 182);
      check("mos", tm, 183);
      check("assign 5", t5, 185);
      check("assign 1", t1, 183);
      a = 1'bx;           // 200: 1 to X
      #20;
      check("1X", t12, 209);
      a = 0;              // 220: X to 0
      #20;
      check("X0", t12, 230);
      en = 0;             // 240: 0 to Z
      #20;
      check("0Z", t12, 243);
      v = 2'b10;          // 260
      #20;
      check("v", tv, 262.5);
      check("z", tz, 263);
      a = 1;              // 280
      #1 b = 1;           // 281
      #20;
      check("late", tc, 287);
      if (fails == 0) $display("PASSED");
      $finish;
   end
endmodule
