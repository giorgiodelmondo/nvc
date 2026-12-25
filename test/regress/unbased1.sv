// Unbased unsized literals: IEEE 1800-2023 section 5.7.1
module sub #(parameter logic [6:0] W = '1, parameter P = '1)
            (input logic [9:0] i, output logic [9:0] o);
  assign o = i ^ W;
endmodule

module unbased1;
  localparam logic [7:0]   L8 = '1;
  localparam               L1 = '1;
  localparam int           LI = '1;
  localparam logic [69:0]  LW = '1;

  typedef struct packed { logic [2:0] a; logic [4:0] b; } s_t;

  logic [7:0]         a = '1;
  logic signed [15:0] s;
  logic [99:0]        w;
  logic               one;
  bit [5:0]           t;
  int                 i;
  s_t                 st;
  wire [11:0]         n1 = '1, n2, nx = 'x, nz = 'z;
  wire [9:0]          p1, p2, p3;
  int                 errors = 0;

  assign n2 = '1;

  sub u1 (.i('0), .o(p1));
  sub #(.W('0), .P('0)) u2 (.i('1), .o(p2));
  sub #(.W(L1)) u3 (.i('0), .o(p3));

  function automatic logic [16:0] ones(input logic [16:0] x = '1);
    return x;
  endfunction

  function automatic logic [8:0] ret;
    input dummy;
    return '1;
  endfunction

  task check(input logic [99:0] got, input logic [99:0] exp, input int id);
    if (got !== exp) begin
      $display("check %0d: %h != %h", id, got, exp);
      errors++;
    end
  endtask

  initial begin
    #1;
    check(a, 8'hff, 1);
    a = '0; check(a, 0, 2);
    a = 'x; check(a, {92'b0, 8'hxx}, 3);
    a = 'Z; check(a, {92'b0, 8'hzz}, 4);
    a = 'X; check(a, {92'b0, 8'hxx}, 5);
    w = '1; check(w, ~100'b0, 6);
    w = 'x; check(w, 100'bx, 7);
    w = 'z; check(w, 100'bz, 8);
    s = '1; check(s, ~100'b0, 9);
    if (s !== -1) begin $display("not -1"); errors++; end
    one = '1; check(one, 1, 10);
    t = 'x; check(t, 0, 11);
    t = '1; check(t, 6'h3f, 12);
    i = '1; if (i != -1) begin $display("int"); errors++; end

    // Context determined by the other operands
    a = 8'h0f;
    check(a & '1, 8'h0f, 20);
    check(a ^ '1, ~100'hf, 21);
    check({a ^ '1}, 8'hf0, 22);
    if (!(8'hff == '1)) begin $display("eq"); errors++; end
    if (100'h1 == '1) begin $display("eq wide"); errors++; end
    check({one ? '1 : a}, 8'hff, 23);
    check(ones(), 17'h1ffff, 24);
    check(ones('1), 17'h1ffff, 25);
    check(ret(0), 9'h1ff, 26);

    // Self-determined: a single bit
    check({'1}, 1, 30);
    check({4'b0, '1}, 5'd1, 31);
    check(8'h1 << '1, 2, 32);
    check(a['1], 1, 33);

    // Unsigned
    s = -4;
    check({s < '1}, 1, 40);
    check({s > 16'sd3}, 0, 41);

    case (a ^ 8'hf0)
      '0: errors++;
      '1: ;
      default: begin $display("case"); errors++; end
    endcase

    st = '{a: '1, b: '0}; check(st, 8'he0, 50);
    st = '{default: '1}; check(st, 8'hff, 51);
    st = '{3'd2, 5'd9}; check(st, {3'd2, 5'd9}, 52);

    check(L8, 8'hff, 60);
    check(L1, 1, 61);
    check($unsigned(LI), 32'hffffffff, 62);
    check(LW, {30'b0, ~70'b0}, 63);
    check(n1, 12'hfff, 70);
    check(n2, 12'hfff, 71);
    check(nx, {88'b0, 12'bx}, 72);
    check(nz, {88'b0, 12'bz}, 73);
    check(p1, 10'h07f, 74);
    check(p2, 10'h3ff, 75);
    check(p3, 10'h001, 76);

    if (errors == 0)
      $display("PASSED");
    else
      $fatal(1, "%0d errors", errors);
  end
endmodule

