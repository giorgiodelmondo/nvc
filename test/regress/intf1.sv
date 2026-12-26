// Interfaces with parameters, modports, tasks and functions
typedef struct packed {
  logic [3:0] a;
  logic [3:0] b;
} pair_t;

interface bus #(parameter W = 8) (input logic clk);
  localparam L = W * 2;
  typedef enum logic [1:0] { A, B, C } state_t;

  logic [W-1:0] d, q;
  logic         v;
  wire [7:0]    w;
  pair_t        p;
  logic [7:0]   mem [0:3];
  int           n;
  real          r;
  string        s;
  event         ev;
  state_t       st;
  logic [7:0]   y;

  assign y = d + 1;

  function automatic logic [7:0] inc(input logic [7:0] a);
    return a + 8'd1;
  endfunction

  task send(input logic [7:0] a);
    d = a;
    v = 1;
    @(posedge clk);
    #1 v = 0;
  endtask

  modport master(input clk, q, output d, v, w, p, mem, n, r, st, s);
  modport slave(input clk, d, v, w, p, n, s, ev, y, inout r, st, mem, output q,
                input .low(p[3:0]), import inc,
                import task send(input logic [7:0] a));
endinterface : bus

module mst(bus.master b);
  initial begin
    b.d = 5;
    b.v = 0;
    b.p = '{a:1, b:2};
    b.n = 7;
    b.mem[1] = 8'h33;
    b.st = b.B;
    b.s = "hello";
    b.r = 0.5;
  end
  assign b.w = 8'ha5;
endmodule

module slv(bus.slave b, input int delay, output logic [7:0] o);
  localparam WW = b.W;
  logic [7:0]     s, t;
  logic [b.L-1:0] big;

  always_comb s = b.d + b.w;
  always_ff @(posedge b.clk) b.q <= b.d;
  assign t = b.d;
  assign o = t ^ 8'hff;

  if (b.W > 7) begin : gg
    logic [b.W-1:0] z;
    assign z = b.d;
    initial #90 $display("%h %0d", z, $bits(z));
  end

  always @(b.ev) $display("event %0s %s", b.st.name(), b.s);

  initial begin
    #20 #delay;
    $display("%h %h %h %h %h %h", s, t, b.q, b.p.a, b.low, b.p[2:1]);
    $display("%0d %h %h %0d %0d", b.n, b.mem[1], b.y, $bits(big), WW);
    -> b.ev;
    b.r = b.r + 1.5;
    #1 $display("%f %h %0d %s", b.r, b.inc(8'h41), b.s.len(), b.s[1]);
    b.send(8'h77);
    $display("%h %b %h", b.q, b.v, s);
    b.st = b.st.next();
    foreach (b.mem[i]) b.mem[i] = i;
    $display("%0d %h %h %0d", b.st, b.mem[3], b.mem[2], $size(b.mem));
  end
endmodule

module intf1;
  logic       clk = 0;
  logic [7:0] o1, o2;

  always #5 clk = ~clk;

  bus b1(clk);
  bus #(.W(6)) b2(.clk);
  mst m1(b1);
  mst m2(.b(b2));
  slv s1(.b(b1.slave), .delay(0), .o(o1));
  slv s2(.b(b2), .delay(10), .o(o2));

  initial begin
    #100 $display("%h %h", o1, o2);
    $finish;
  end
endmodule
