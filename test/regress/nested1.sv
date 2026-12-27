// Modules declared inside other modules, see 1800-2023 section 23.4
module nested1_same (output int o);
  assign o = 1;     // Hidden by the nested module with the same name
endmodule

interface nested1_if;
  logic [7:0] data = 8'h21;
endinterface

module nested1_a #(parameter int W = 4) (input logic [W-1:0] i,
                                         output logic [W-1:0] o,
                                         output int total);
  typedef struct packed { logic [W-1:0] hi; logic [W-1:0] lo; } pair_t;
  localparam int N = W * 2;
  logic [W-1:0] mid;
  int count = 0, size[2];

  function automatic int scale(input int x);
    int r = x * W;
    return r + 1;
  endfunction

  task bump(input int n);
    count += n;
  endtask

  // Uses the names of the enclosing module
  module stage #(parameter int K = 1) (input logic [W-1:0] a,
                                       output logic [W-1:0] q);
    pair_t p;
    int scaled = scale(K);
    always_comb begin
      p = '{hi: a, lo: ~a};
      q = p.hi ^ K;
    end
    initial #1 bump(K);
  endmodule

  module helper;
    int w = $bits(pair_t);
    int n = N;
    initial begin
      #2 size[0] = w;
      size[1] = scale(10);
    end
  endmodule

  stage #(3) s1 (i, mid);
  stage #(.K(5)) s2 (.a(mid), .q(o));
  assign total = count;
endmodule

module nested1_b;
  int r;
  module nested1_same (output int o);
    assign o = 2;
  endmodule
  module stage (output int o);     // Not the same as nested1_a.stage
    int c;
    nested1_same u (c);            // Another nested module
    assign o = c + 5;
  endmodule
  stage s (r);
endmodule

module nested1_t #(parameter type T = logic [7:0]);
  T v, all[3];
  module fill #(parameter int I = 0);
    T local_v;
    initial begin
      #1 all[I] = I + 1;
      local_v = '1;
      if (I == 0) v = local_v;
    end
  endmodule
  for (genvar i = 0; i < 3; i++) begin : g
    fill #(i) f ();
  end
endmodule

module nested1;
  logic [3:0] i4 = 4'h9, o4a, o4b;
  logic [9:0] i10 = 10'h155, o10;
  int ta, tb, tc, r1, r2;
  int order = 0, ticks = 0, prog_done = 0, arr[3];
  logic clk = 0;
  logic failed = 0;
  nested1_if bus ();

  nested1_a u1 (i4, o4a, ta);
  nested1_a u2 (~i4, o4b, tb);
  nested1_a #(10) u3 (i10, o10, tc);
  nested1_b u4 ();
  nested1_same u5 (r1);
  nested1_t u6 ();
  nested1_t #(.T(logic signed [2:0])) u7 ();

  // Instantiated once as it does not have ports
  module monitor;
    int seen = 0;
    always @(posedge clk) begin
      seen++;
      ticks <= ticks + 1;
    end
    module deeper;
      int level = 0;
      initial #3 level = order + 7;
    endmodule
    initial #1 order = 1;
  endmodule

  // Has ports and is not used
  module unused (input logic x);
    initial begin
      $display("FAILED unused");
      failed = 1;
    end
  endmodule

  module elem (input logic [1:0] sel);
    initial #1 arr[sel] = sel + 40;
  endmodule
  elem e[2:0] (.sel({2'd2, 2'd1, 2'd0}));

  module reader (output logic [7:0] d);
    assign d = bus.data + 1;
  endmodule
  logic [7:0] rd;
  reader rdr (.d(rd));

  module dotstar (input logic [3:0] i4, output int r2);
    parameter P = 1;
    assign r2 = i4 + P;
  endmodule
  dotstar ds (.*);
  defparam ds.P = 11;

  interface link #(parameter int M = 8);
    logic [M-1:0] w;
    int copy;
    modport src (output w);
    always @(w) copy = w + order;
  endinterface
  link #(12) lk ();
  module sender (link.src out);
    initial #2 out.w = 12'habc;
  endmodule
  module receiver (link in, output int got);
    always_comb got = in.w;
  endmodule
  int got;
  sender sd (lk);
  receiver rc (.in(lk), .got);

  program prog;
    initial begin
      prog_done <= 1;
      #20;      // The simulation stops when the program ends
    end
  endprogram

  task check(input int num, input logic ok);
    if (!ok) begin
      $display("FAILED %0d", num);
      failed = 1;
    end
  endtask

  initial begin
    repeat (6) #1 clk = ~clk;
    #1;
    check(1, o4a === (4'h9 ^ 4'd3 ^ 4'd5) && o4b === (4'h6 ^ 4'd3 ^ 4'd5));
    check(2, o10 === (10'h155 ^ 10'd3 ^ 10'd5));
    check(3, ta == 8 && tb == 8 && tc == 8);
    check(4, u1.size[0] == 8 && u3.size[0] == 20);
    check(5, u1.size[1] == 41 && u2.size[1] == 41 && u3.size[1] == 101);
    check(6, u1.s1.scaled == 13 && u3.s2.scaled == 51);
    check(7, u1.helper.n == 8 && u3.helper.n == 20);
    check(8, u1.count == 8 && u3.N == 20);
    check(9, u4.r == 7 && r1 == 1);
    check(10, u6.v === 8'hff && u6.all[0] === 1 && u6.all[2] === 3);
    check(11, u7.v === 3'b111 && u7.all[1] === 2 && u7.g[2].f.I == 2);
    check(12, monitor.seen == 3 && ticks == 3);
    check(13, monitor.deeper.level == 8);
    check(14, arr[0] == 40 && arr[1] == 41 && arr[2] == 42);
    check(15, rd === 8'h22);
    check(16, r2 == 20);
    check(17, prog_done == 1);
    check(18, got == 'habc && lk.copy == 'habd);
    if (!failed) $display("PASSED");
    $finish;
  end
endmodule
