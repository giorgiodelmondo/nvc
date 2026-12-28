// Bidirectional switches
module sw_pad (inout pad, input en, output in, input out, oe);
   wire core;
   tranif1 t (pad, core, en);
   assign core = oe ? out : 1'bz;
   assign in = core;
endmodule

module switch1;
   integer fails = 0;

   task check(input [159:0] name, input [7:0] got, input [7:0] want);
      if (got !== want) begin
         $display("FAILED %0s: %b, expected %b", name, got, want);
         fails = fails + 1;
      end
   endtask

   // Always closed
   wire a, b;
   reg r = 1'bz, s = 1'bz;
   assign a = r;
   assign b = s;
   tran t1 (a, b);

   // Transmission gate: two switches in parallel
   wire c, d;
   reg cr = 1'bz, dr = 1'bz, en = 0;
   assign c = cr;
   assign d = dr;
   tranif1 t2 (c, d, en);
   tranif0 t3 (c, d, ~en);

   // Chain and loop
   wire [3:0] n;
   reg [3:0] nr = 4'bz, ns = 4'b0;
   assign n = nr;
   tranif1 l0 (n[0], n[1], ns[0]);
   tranif1 l1 (n[1], n[2], ns[1]);
   tranif1 l2 (n[2], n[3], ns[2]);
   tranif1 l3 (n[3], n[0], ns[3]);

   // Strengths: a resistive switch and pull ups
   wire e, f, g;
   reg er = 1'bz, fr = 1'bz, gn = 0;
   assign e = er;
   assign (pull1, pull0) f = fr;
   rtran t4 (e, f);
   rtranif1 t5 (e, g, gn);
   pullup (weak1) p1 (g);

   // Arrays of switches and tri1 nets
   tri1 [3:0] h;
   wire [3:0] k;
   reg [3:0] kr = 4'bz, ke = 4'b0;
   assign k = kr;
   tranif1 ta [3:0] (h, k, ke);

   // Through ports
   wire pad;
   reg padr = 1'bz, pen = 1, o = 0, oe = 0;
   wire in;
   assign pad = padr;
   sw_pad u (.pad(pad), .en(pen), .in(in), .out(o), .oe(oe));

   // Delays
   wire x, y;
   reg xr = 1, xe = 0;
   assign x = xr;
   tranif1 #(3, 5) t6 (x, y, xe);
   integer when_y = 0;
   always @(y) when_y = $time;

   integer changes = 0;
   always @(b) changes = changes + 1;

   initial begin
      #1 check("zz", {a, b}, 2'bzz); changes = 0;
      r = 1; #1 check("left", {a, b}, 2'b11);
      r = 1'bz; #1 check("released", {a, b}, 2'bzz);
      s = 0; #1 check("right", {a, b}, 2'b00);
      r = 1; #1 check("conflict", {a, b}, 2'bxx);
      s = 1; #1 check("same", {a, b}, 2'b11);
      check("changes", changes, 5);

      cr = 1; #1 check("open", {c, d}, 2'b1z);
      en = 1; #1 check("closed", {c, d}, 2'b11);
      cr = 1'bz; #1 check("no latch", {c, d}, 2'bzz);
      dr = 0; #1 check("back", {c, d}, 2'b00);
      en = 1'bx; #1 check("unknown", {c, d}, 2'bx0);
      cr = 0; #1 check("both 0", {c, d}, 2'b00);
      en = 0; dr = 1; #1 check("open again", {c, d}, 2'b01);

      ns = 4'b1111; nr = 4'bzz1z; #1 check("ring", n, 4'b1111);
      nr = 4'bzzzz; #1 check("ring off", n, 4'bzzzz);
      nr = 4'b0zzz; #1 check("ring 0", n, 4'b0000);
      ns = 4'b0011; #1 check("split", n, 4'b0zzz);
      nr = 4'b0zz1; #1 check("split 2", n, 4'b0111);
      force n[1] = 0; #1 check("force", n, 4'b000x);
      release n[1]; #1 check("release", n, 4'b0111);

      er = 1; #1 check("strong", {e, f}, 2'b11);
      fr = 0; #1 check("pull 0", {e, f}, 2'b1x);
      er = 1'bz; #1 check("weak 0", {e, f}, 2'b00);
      check("pull up", g, 1);
      gn = 1; #1 check("weak and medium", g, 1);
      er = 0; #1 check("strong 0", g, 0);

      #1 check("tri1", h, 4'b1111); check("open k", k, 4'bzzzz);
      ke = 4'b0110; #1 check("k", k, 4'bz11z);
      kr = 4'b0000; #1 check("h", h, 4'b1001);

      padr = 1; #1 check("pad in", in, 1);
      padr = 1'bz; #1 check("pad z", in, 1'bz);
      oe = 1; #1 check("pad out", pad, 0);
      pen = 0; #1 check("pad off", pad, 1'bz);

      #(100 - $time) xe = 1;
      #10 check("delay on", when_y, 103); check("y", y, 1);
      xe = 0;
      #10 check("delay off", when_y, 115); check("y off", y, 1'bz);

      if (fails == 0) $display("PASSED");
   end
endmodule
