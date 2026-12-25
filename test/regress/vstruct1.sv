module vstruct1;
  typedef struct packed { logic [3:0] a, b; } pair_t;

  typedef struct packed { logic v; pair_t p; bit [2:0] c; } nest_t;

  pair_t p, q;
  nest_t s;

  function automatic pair_t swap(input pair_t x);
    pair_t r;
    r.a = x.b;
    r.b = x.a;
    return r;
  endfunction

  function automatic nest_t make(input logic v, input logic [3:0] a, b);
    nest_t r;
    r.p.b = b;
    r.v = v;
    r.p.a = a;
    r.c = 3'b1x1;
    return r;
  endfunction

  task check(input int id, input logic [15:0] value, input logic [15:0] expect);
    if (value !== expect) begin
      $display("FAILED %0d: %b != %b", id, value, expect);
      $finish;
    end
  endtask

  initial begin
    p = swap(8'h3c);
    check(1, p, 8'hc3);
    s = make(1, 4'h5, 4'ha);
    check(2, s, 13'b1_0101_1010_101);

    begin
      pair_t l;
      logic  c;
      l.b = 4'h7;
      check(3, l, 8'bxxxx_0111);
      l.a = 4'h2;
      check(4, l, 8'h27);
      l.a++;
      check(5, l, 8'h37);
      l.b += 2;
      check(6, l, 8'h39);
      {c, l.b} = 5'h1e;
      check(7, l, 8'h3e);
      check(8, c, 1);
      q = l;
      check(9, q, 8'h3e);
    end

    // Bit and part selects of structs and their members
    q = 8'h5c;
    check(10, q.b[3:2], 2'b11);
    check(11, q[7:4], 4'h5);
    check(12, q[6], 1);
    q.a[0] = 0;
    check(13, q, 8'h4c);
    q[1:0] = 2'b11;
    check(14, q, 8'h4f);
    s.p[4] = 0;
    check(15, s, 13'b1_0100_1010_101);

    // Two-state member of a four-state struct
    s.c <= 3'bz1x;
    #1;
    check(16, s, 13'b1_0100_1010_010);

    $display("PASSED");
    $finish;
  end
endmodule
