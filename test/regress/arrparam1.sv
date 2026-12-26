package arrparam1_pack;
  localparam logic [7:0] ROM [4] = '{8'h11, 8'h22, 8'h33, 8'h44};
  typedef struct packed { logic [3:0] a; logic [3:0] b; } ab_t;
  localparam ab_t ABS [2:1] = '{'{4'd1, 4'd2}, '{a: 4'd3, b: 4'd4}};
  function automatic logic [7:0] get(int k);
    return ROM[k];
  endfunction
endpackage

module arrparam1 #(parameter int W = 8);
  import arrparam1_pack::*;
  localparam int unsigned T [0:2] = '{100, 200, 300};
  localparam logic [W-1:0] D2 [2][3] = '{'{1, 2, 3}, '{4, 5, 6}};
  localparam logic [71:0] WIDE [2] = '{72'h112233445566778899, '1};
  localparam logic signed [3:0] SG [2] = '{-4'sd1, 4'sd3};
  localparam real R [2] = '{1.5, 2.5};
  typedef enum logic [1:0] { X0, X1, X2 } en_t;
  localparam en_t EN [3] = '{X2, X0, X1};

  logic [1:0] i;
  logic [7:0] y, z;
  integer errors = 0;

  assign y = ROM[i];
  always_comb z = get(i) + D2[1][i];

  initial begin
    for (int k = 0; k < 4; k++) begin
      i = k; #1;
      if (y !== 8'h11 * (k + 1)) errors++;
      if (ROM[i][3:0] !== k + 1) errors++;
      if (ROM[i][k] !== y[k]) errors++;
      if (k < 3 && z !== y + 4 + k) errors++;
    end
    if (z !== 8'hxx) errors++;
    for (int k = 0; k < 3; k++) if (T[k] !== 100 * (k + 1)) errors++;
    for (int a = 0; a < 2; a++)
      for (int b = 0; b < 3; b++) begin
        if (D2[a][b] !== a * 3 + b + 1) errors++;
        if (D2[a][b][1:0] !== 2'(a * 3 + b + 1)) errors++;
      end
    if (D2[1][2] !== 6) errors++;
    i = 1;
    if (ABS[i].a !== 3 || ABS[i].b !== 4) errors++;
    i = 2;
    if (ABS[i].a !== 1 || ABS[i] !== 8'h12) errors++;
    i = 0;
    if (WIDE[i] !== 72'h112233445566778899) errors++;
    if (WIDE[i][71:64] !== 8'h11) errors++;
    if (SG[i] >= 0 || SG[i] + 0 != -1) errors++;
    if (R[0] != 1.5) errors++;
    if (EN[i] != X2) errors++;
    $display("%s", EN[i].name());
    i = 1;
    if (WIDE[i] !== 72'hffffffffffffffffff) errors++;
    if (SG[i] != 3 || R[1] != 2.5) errors++;
    i = 'x;
    if (ROM[i] !== 8'hxx) errors++;
    if (T[i] !== 0 && T[i] !== 32'bx) errors++;
    if (errors == 0) $display("PASSED");
    else $display("FAILED %0d", errors);
  end
endmodule
