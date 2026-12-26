// Members of a constant structure in constant expressions
module sub #(parameter int W = 1) (output int w);
  assign w = W;
endmodule

module constmem1;
  typedef struct packed { logic [3:0] a; logic [3:0] b; } pair_t;
  typedef struct packed { pair_t x; logic [7:0] y; } both_t;

  localparam both_t K = '{x: '{a: 4'd3, b: 4'd5}, y: 8'd9};
  localparam int N = K.x.b + 1;
  logic [K.x.a:0] v;
  int w;

  sub #(.W(K.y)) u (.w(w));

  if (K.x.a == 3) begin : g
    initial begin
      #1;
      if (N == 6 && $bits(v) == 4 && w == 9)
        $display("PASSED");
      else
        $display("FAILED %0d %0d %0d", N, $bits(v), w);
    end
  end
endmodule
