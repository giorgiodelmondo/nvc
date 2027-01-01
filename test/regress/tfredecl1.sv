// A port of a task which is declared again with its type
typedef struct packed { logic [3:0] a, b; } pair_t;
typedef logic [5:0] six_t;

module tfredecl1;
  int errors = 0;
  `define CHECK(got, want) if ((got) !== (want)) begin errors++; \
    $display("FAILED line %0d: %b /= %b", `__LINE__, got, want); end

  task split;
    input x;
    output y;
    output z;
    pair_t x;
    logic [3:0] y;
    six_t z;
    y = x.b;
    z = {x.a, 2'b01};
  endtask

  function [7:0] join2;
    input h, l;
    six_t h;
    logic signed [1:0] l;
    join2 = {h, l};
  endfunction

  logic [3:0] y;
  logic [5:0] z;

  initial begin
    split(8'hc5, y, z);
    `CHECK(y, 4'h5)
    `CHECK(z, 6'b110001)
    `CHECK(join2(6'h3f, 2'b10), 8'hfe)
    if (errors == 0) $display("PASSED");
  end
endmodule
