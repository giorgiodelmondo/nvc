// Memories of all types with --dump-arrays
module vwavemem3;
  typedef enum logic [1:0] {A, B, C} abc_t;
  typedef struct { abc_t e; logic [3:0] v [2]; } rec_t;
  typedef logic [3:0] nib2_t [2];

  int              i [2];
  abc_t            e [1:0];
  rec_t            s [2];
  logic [1:0][1:0] p [2][2];
  nib2_t           n [2];
  int              one;

  initial begin
    #1 i[1] = 7;
    e[1] = B;
    s[0].e = C;
    s[1].v[1] = 4'd9;
    p[1][0] = 4'b0110;
    n[0][1] = 4'd3;
    #1 e[0] = A;
    s[1].e = B;
    $display("PASSED");
  end
endmodule
