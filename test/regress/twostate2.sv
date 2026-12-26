// Two-state variables over 64 bits
module twosub (input logic [99:0] i, output logic [99:0] o);
  assign o = i;
endmodule

module twoin (input bit [99:0] i, output bit [99:0] o);
  assign o = i;
endmodule

module twostate2;
  typedef bit [99:0]        b100_t;
  typedef bit signed [64:0] s65_t;

  logic [99:0]  l = {4'b1xz1, 92'h1, 4'bx1z0};
  logic [69:0]  allx = 'x;
  bit [99:0]    b, b2;
  s65_t         s;
  bit [30:0]    n;
  bit           one;
  logic         four;
  integer       i;
  int           errors = 0;

  localparam b100_t P = {4'b1xz1, 96'bx};
  localparam bit [99:0] K = {4'b1001, 92'h1, 4'b0100};

  task check(int line, logic [127:0] got, logic [127:0] want);
    if (got !== want) begin
      $display("line %0d: got %b but expected %b", line, got, want);
      errors++;
    end
  endtask

  function automatic logic [99:0] ident(b100_t x);
    return x;
  endfunction

  function automatic b100_t conv(logic [99:0] x);
    return x;
  endfunction

  function automatic b100_t conv2(logic [99:0] x);
    conv2 = x;
  endfunction

  bit [99:0] c;
  always_comb c = l;

  // Conversion of the value of an output port
  bit [99:0] p1;
  bit [79:0] p2;
  logic [19:0] p3;
  twosub u1 (.i(l), .o(p1));
  twosub u2 (.i(l), .o({p2, p3}));

  logic [99:0] p4;
  twoin u3 (.i(l), .o(p4));

  bit [99:0] w = {4'b1xz1, 92'h1, 4'bx1z0};

  initial begin
    check(`__LINE__, w, K);
    #1;
    check(`__LINE__, c, K);
    check(`__LINE__, p1, K);
    check(`__LINE__, {p2, p3}, {K[99:20], l[19:0]});
    check(`__LINE__, p4, K);
    check(`__LINE__, P, {4'b1001, 96'b0});

    b = l;
    check(`__LINE__, b, K);
    b2 <= l;
    #1;
    check(`__LINE__, b2, K);
    b = 'x;
    check(`__LINE__, b, 0);
    s = 'z;
    check(`__LINE__, s, 0);
    check(`__LINE__, ident(l), K);
    check(`__LINE__, conv(l), K);
    check(`__LINE__, conv2(l), K);
    check(`__LINE__, b100_t'(l), K);
    b = '1;
    b[80:10] = allx;
    check(`__LINE__, b, {{19{1'b1}}, 71'b0, {10{1'b1}}});

    begin
      automatic b100_t a = l;
      check(`__LINE__, a, K);
      a = '1;
      a[80:10] = allx;
      check(`__LINE__, a, {{19{1'b1}}, 71'b0, {10{1'b1}}});
    end

    // Only the two-state parts of a concatenation are converted
    {four, one} = 2'bxx;
    check(`__LINE__, {four, one}, 2'bx0);
    {four, b, one} = {1'bz, l, 1'bx};
    check(`__LINE__, {four, one}, 2'bz0);
    check(`__LINE__, b, K);
    {four, n, one} <= '1;
    #1;
    check(`__LINE__, {four, n, one}, {33{1'b1}});
    {four, n, one} <= 'x;
    #1;
    check(`__LINE__, {four, n, one}, {1'bx, 32'b0});

    // Bits outside the bounds are zero
    b = '1;
    n = '1;
    i = 95;
    check(`__LINE__, b[i +: 8], 8'h1f);
    check(`__LINE__, b[i +: 70], 70'h1f);
    i = 20;
    check(`__LINE__, n[i +: 70], 70'h7ff);
    check(`__LINE__, n[i +: 70] >> 1, 70'h3ff);
    i = 'x;
    check(`__LINE__, b[i +: 70], 0);
    check(`__LINE__, n[i +: 4], 0);

    // Context wider than 64 bits
    b = n + n;
    check(`__LINE__, b, 100'hfffffffe);
    b = -n;
    check(`__LINE__, b, 100'hfffffffffffffffff80000001);
    b = ~n;
    check(`__LINE__, b, 100'hfffffffffffffffff80000000);
    b = 1;
    b += n;
    check(`__LINE__, b, 100'h80000000);

    if (errors == 0)
      $display("PASSED");
    else
      $display("FAILED: %0d errors", errors);
  end
endmodule
