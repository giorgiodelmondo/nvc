// The name of a type can be used again for an item or an instance
typedef logic [3:0] Shared;
typedef logic [5:0] Unit;

module Unit(output int id);
  assign id = 7;
endmodule

module counted #(parameter int WIDTH = 5, Shared INIT = 1)
  (output int w, output int i);
  assign w = WIDTH + $bits(INIT);
  assign i = INIT;
endmodule

module typename2;
  int errors = 0;
  int id, w, i;
  `define CHECK(got, want) if ((got) !== (want)) begin errors++; \
    $display("FAILED line %0d: %b /= %b", `__LINE__, got, want); end

  // The names of the enumeration are visible in the module
  struct { enum { RED, GREEN = 5 } color; logic [2:0] n; } st;

  if (1) begin : Shared
    localparam VALUE = 3;
    logic [1:0] x = 2;
  end

  Unit u(id);
  counted #(.INIT(9)) c(w, i);

  function Unit;
    input a;
    Unit = a;
  endfunction

  initial begin
    #1;
    `CHECK(id, 7)
    `CHECK(w, 9)
    `CHECK(i, 9)
    `CHECK(Shared.VALUE, 3)
    `CHECK(Shared.x, 2'd2)
    `CHECK(Unit(1'b1), 1'b1)
    st.color = GREEN;
    `CHECK(st.color, 5)
    if (errors == 0) $display("PASSED");
  end
endmodule
