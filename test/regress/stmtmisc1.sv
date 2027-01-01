// Small forms of statements: a delay before a based number, an attribute
// before a null statement, a method called as a statement, and a delay in an
// assignment to a part of a member of an object
class Box;
  logic [31:0] v;
endclass

module stmtmisc1;
  int errors = 0, i = 4;
  logic [7:0] a, b = 8'ha5;
  int q [$] = '{1, 2};
  Box x = new;
  `define CHECK(got, want) if ((got) !== (want)) begin errors++; \
    $display("FAILED line %0d: %b /= %b", `__LINE__, got, want); end

  initial begin
    a = 8'h0;
    a = #1 'h12;
    `CHECK(a, 8'h12)
    `CHECK($time, 64'd1)
    (* keep *);
    #1 (* full = 1 *);
    `CHECK($time, 64'd2)
    q.size();

    x.v = 0;
    fork
      x.v[i +: 8] = #2 b;
      #1 begin b = 0; i = 8; end
    join
    `CHECK(x.v, 32'h0000a500)
    i = 15;
    b = 8'h3c;
    x.v[i -: 4] = #1 b;
    `CHECK(x.v, 32'h0000c500)
    if (errors == 0) $display("PASSED");
  end
endmodule
