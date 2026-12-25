module vtwostate1_sub (
    input bit          clk,
    input bit [3:0]    a,
    output bit [3:0]   y,
    output logic [3:0] z );
  assign y = a;
  always @(posedge clk) z <= a;
endmodule

module vtwostate1;
  typedef struct packed { bit [3:0] a; bit [3:0] b; } two_t;
  typedef struct packed { bit [3:0] a; logic [3:0] b; } mixed_t;
  typedef enum { E0, E1 } enum_t;

  bit         b;
  bit [7:0]   v, m [0:3];
  bit [99:0]  w, wi = 100'd5;
  byte        y;
  shortint    s;
  int         i;
  longint     l;
  logic [3:0] x4;
  logic       lx, clk;
  two_t       two;
  mixed_t     mixed;
  enum_t      e;
  wire  [3:0] py, pz;

  vtwostate1_sub u (clk, x4, py, pz);

  function automatic int count(input logic [7:0] in);
    int n;                      // Starts from zero
    bit [7:0] t;
    t = in;
    for (int k = 7; k >= 0; k = k - 1)
      n += t[k];
    t[3:0] = in[3:0];
    if (t !== v) begin
      $display("FAILED in count: %b %b", t, v);
      $finish;
    end
    return n;
  endfunction

  task check(input int id, input logic [99:0] value, input logic [99:0] expect);
    if (value !== expect) begin
      $display("FAILED %0d: %b != %b", id, value, expect);
      $finish;
    end
  endtask

  initial begin
    // Default initial values
    check(1, b, 0);
    check(2, v, 0);
    check(3, m[2], 0);
    check(4, w, 0);
    check(5, y, 0);
    check(6, s, 0);
    check(7, i, 0);
    check(8, l, 0);
    check(9, x4, {96'b0, 4'bxxxx});
    check(10, two, 0);
    check(11, e, 0);
    check(12, wi, 5);

    // X and Z are converted to zero
    x4 = 4'b1x0z;
    v = x4;
    check(13, v, 8'b1000);
    i = x4;
    check(14, i, 8);
    b = lx;
    check(15, b, 0);
    v = 8'bxxxx_1111;
    check(16, v, 8'h0f);
    v[0] = lx;
    check(17, v, 8'h0e);
    v[7:4] = x4;
    check(18, v, 8'h8e);
    m[1] = {x4, x4};
    check(19, m[1], 8'h88);
    y <= x4;
    #1;
    check(20, y, 8);
    two = 8'bz1x1_1111;
    check(21, two, 8'b0101_1111);
    two.a = x4;
    check(22, two, 8'h8f);
    mixed = 8'bx1x1_x1x1;
    check(23, mixed.a, 4'b0101);
    check(24, mixed.b, 4'bx1x1);
    v = 8'b1010_1100;
    check(25, count(8'b1z1x_11z0), 4);

    // Out of range elements are zero
    i = 9;
    check(26, v[i], 0);

    // Ports
    check(27, py, 4'b1000);
    clk = 0;
    #1 clk = 1;
    #1 check(28, pz, 4'b1000);

    // Selects of a local variable
    begin : local_block
      int j;
      logic [2:0] g;
      j = 13;
      g = j[2:0];
      check(29, g, 3'b101);
      j[1:0] = 2'b1x;
      check(30, j, 14);
    end

    w = {100{1'b1}};
    w[98] = 0;
    check(31, w, {1'b1, 1'b0, {98{1'b1}}});

    {b, v} = 9'b1xx1_1zz1x;
    check(32, {b, v}, 9'b1_0011_0010);

    $display("PASSED");
    $finish;
  end
endmodule
