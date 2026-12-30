// Assignment patterns assigned to part of a packed array
module sub #(parameter W = 32, N = 3, FW = 8)
            (input logic [N-1:0] e, output logic [1:0][W-1:0] o);
   for (genvar i = 0; i < 5; i++) begin : g
      if ((i + 1) * FW <= W && i < N)
         assign o[0][(i+1)*FW-1:i*FW] = '{default: e[i]};
      else if (i * FW < W && i < 4)
         assign o[0][W-1:i*FW] = '{default: 1'b1};
   end
   assign o[1][W-1:FW] = '{default: 1'b0};
   assign o[1][FW-1:0] = '{0: 1'b1, 2: 1'b1, default: 1'b0};
endmodule

module pattern10;
   typedef struct packed { logic [3:0] x, y; } pair_t;

   parameter     W = 4;
   logic [2:0]       e = 3'b101;
   logic [1:0][31:0] o;
   logic [1:0][7:0]  r;
   logic [3:0][7:0]  a;
   pair_t [3:0]      b;
   logic [7:0]       q, z;
   bit [15:0]        c;
   logic             one = 1;
   int               n, i = 2;

   sub u (e, o);

   assign r[1][7:4] = '{default: one};
   assign r[1][3:0] = '{default: 1'b0};
   assign r[0][W+:4] = '{one, 1'b0, 1'b1, one};
   assign r[0][W-1:0] = '{3: one, default: 1'b0};

   initial begin
      a = 0;
      a[2:1] = '{8'h11, 8'h22};
      b[3:2] = '{'{4'h1, 4'h2}, '{x: 4'h3, y: 4'h4}};
      b[1:0] = '{default: '{default: 4'h9}};
      q[7:4] = '{default: one};
      q[W-1:0] = '{default: 1'b0};
      z = 0;
      z[i+:2] = '{default: one};
      z[7:6] <= '{1'b1, 1'b0};
      n = 0;
      n[7:4] = '{default: 1'b1};
      c = 16'h0f00;
      c[3-:2] = '{1'b1, 1'b0};
      #1;
      if (r !== 16'hf0b8) $fatal(1, "r %h", r);
      if (a !== 32'h00112200) $fatal(1, "a %h", a);
      if (b !== 32'h12349999) $fatal(1, "b %h", b);
      if (q !== 8'hf0 || z !== 8'h8c) $fatal(1, "q %h z %h", q, z);
      if (n !== 32'hf0 || c !== 16'h0f08) $fatal(1, "n %h c %h", n, c);
      if (o !== 64'h00000005ffff00ff) $fatal(1, "o %h", o);
      $display("PASSED");
   end
endmodule
