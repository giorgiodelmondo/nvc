// Constant and variable selects of array parameters in functions, generate
// statements and other parameters
module arrparam2_sub #(parameter N = 2) (output logic [7:0] q, input int i);
  localparam int U [2] = '{N, N * 2};
  assign q = U[i];
endmodule

module arrparam2;
  localparam logic [7:0] T [4] = '{1, 2, 3, 4};
  localparam logic [7:0] TT [3] = '{T[1], T[T[0][1:0]], T[2][1:0]};
  localparam S = T[1];
  typedef enum logic [1:0] { X0, X1, X2 } en_t;
  localparam en_t EN [3] = '{X2, X0, X1};
  localparam en_t PR = EN[0].prev();

  int i = 1, errors = 0;
  wire [7:0] a, b;
  logic comb;
  logic [T[0][3:0] + 2:0] v;

  function automatic int sum();
    sum = 0;
    for (int k = 0; k < 4; k++)
      sum += T[k];
  endfunction

  function int get(int k);
    localparam int LT [3] = '{10, 20, 30};
    return LT[k];
  endfunction

  localparam SUM = sum();

  arrparam2_sub #(3) s1 (a, i);
  arrparam2_sub s2 (b, i);

  always_comb comb = T[i] == 2;

  if (T[2] == 3) begin : g
    wire ok = 1;
  end

  initial begin
    #1;
    if (T[i] !== 2 || SUM !== 10 || S !== 2 || $size(T) !== 4) errors++;
    if (get(i) !== 20 || get(2) !== 30 || !comb || g.ok !== 1) errors++;
    if (a !== 6 || b !== 4) errors++;
    if (TT[0] !== 2 || TT[1] !== 2 || TT[2] !== 3) errors++;
    if (T[2][1:0] !== 3 || T[3][2] !== 1 || T[i][3-:2] !== 0) errors++;
    if (PR !== X1 || EN[0].name() != "X2" || $bits(v) !== 4) errors++;
    i = 3; #1;
    if (comb) errors++;
    if (errors == 0) $display("PASSED");
    else $display("FAILED %0d", errors);
  end
endmodule
