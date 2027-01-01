// Conditions of the events in $setuphold and $recrem, a notifier which is an
// output in the header, and a path with a data source but without an edge
`timescale 1ns/1ns
module cell_m(input clk, d, ten, cen, output reg n1, n2, output q);
  assign q = d;
  initial begin n1 = 0; n2 = 0; end
  specify
    (clk => (q : d)) = 0;
    $setuphold(posedge clk, posedge d, 5, 5, n1, ten, cen);
    $recrem(posedge clk, posedge d, 5, 5, n2, ten, cen);
  endspecify
endmodule

module tchkcond1;
  reg clk, d, ten, cen, ok;
  wire n1, n2, q;

  cell_m u(clk, d, ten, cen, n1, n2, q);

  initial begin
    ok = 1; clk = 0; d = 0; ten = 0; cen = 1;
    // The first event is not enabled
    #10 clk = 1;
    #2 d = 1;
    #1 if (n1 !== 0 || n2 !== 0) ok = 0;
    clk = 0; d = 0; ten = 1; cen = 0;
    // The second event is not enabled
    #10 d = 1;
    #2 clk = 1;
    #1 if (n1 !== 0 || n2 !== 0) ok = 0;
    clk = 0; d = 0; ten = 1'bx; cen = 1;
    // The value x does not enable an event
    #10 clk = 1;
    #2 d = 1;
    #1 if (n1 !== 0 || n2 !== 0) ok = 0;
    if (ok) $display("PASSED");
    else $display("FAILED");
  end
endmodule
