module leaf (input logic i, output logic o);
  assign o = i;
endmodule

module drv1;
  logic b, clk; int n;
  logic a1, a2, a3, a4, a6, a7; logic [3:0] v1, v2, v3; logic a8;
  always_comb a1 = b;
  always_comb a1 = ~b;               // Error
  always_ff @(posedge clk) a2 <= b;
  always_ff @(negedge clk) a2 <= b;  // Error
  assign a3 = b;
  initial a3 = 1;                    // Error
  assign a4 = b;
  assign a4 = ~b;                    // Error
  always_ff @(posedge clk) a6 <= b;
  initial a6 = 0;                    // Warning
  always_comb a7 = b;
  always @(posedge clk) a7 = b;      // Error
  always_comb v1[2:0] = b;
  always_comb v1[3:2] = b;           // Error
  always_comb v2 = b;
  assign v2[n] = b;                  // Warning
  always_comb v3[1] = b;
  always_ff @(posedge clk) v3[n] <= b; // Warning
  function void set(input logic x);
    a8 = x;
  endfunction
  always_comb set(b);
  always_comb a8 = b;                // Error
endmodule

module drv2;
  logic b, a5, a9, b1; logic [3:0] g1;
  leaf u1 (b, a5);
  always_comb a5 = b;                // Error
  leaf u2 (b, a9);
  leaf u3 (b, a9);                   // Error
  for (genvar i = 0; i < 4; i++) begin : ok
    logic t;
    always_comb t = b;
    always_ff @(posedge b) g1[i] <= t;
  end
endmodule

module drv3;
  logic b; logic [3:0] g1;
  for (genvar i = 0; i < 3; i++) begin : g
    always_comb g1[i +: 2] = b;      // Error
  end
endmodule

module drv4;
  parameter W = 8;
  logic clk; logic [1:0] a; logic [7:0] d;
  logic [W-1:0] q, m [4], r;
  always_ff @(posedge clk) q[W-1] <= d[0];
  always_ff @(posedge clk) q[W/2 +: W/2] <= 0;  // Error
  always_ff @(posedge clk) m[a] <= d;
  always_ff @(posedge clk) m[a+1] <= d;         // Warning
  always_ff @(posedge clk) for (int i = 0; i < 4; i++) r[i] <= d[i];
  always_ff @(posedge clk) r[7:4] <= d[7:4];    // Warning
  always_comb r[a] = 1;                         // Reported once
endmodule

module driver1;
  drv1 u1 ();
  drv2 u2 ();
  drv3 u3 ();
  drv3 u4 ();                        // Reported once
  drv4 u5 ();
endmodule
