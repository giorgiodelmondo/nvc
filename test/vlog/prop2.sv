checker c1(input logic a);                                  // Error
endchecker : c1

module prop3;
endmodule

module prop2(input logic clk, a, b, output logic y, output logic [1:0] z);
  sequence s1; a ##1 b; endsequence
  property p1; s1 |-> b; endproperty : p2                   // Error
  clocking cb @(posedge clk); input a; endclocking
  let both(x, y) = x && $past(y);
  assert property (a |-> );                                 // Error
  assert property (@(posedge clk) a b);                     // Error
  assert property (@(posedge clk) a |-> b [* 2) );          // Error
  property p3; a |-> b; endsequence                         // Error
  endproperty
  assign y = s1;                                            // Error
  always @(cb) z[0] <= a;                                   // Error
  initial $display(both(a, b));                             // Error
  assert property (undeclared |-> a);                       // OK
  assert property (a) else begin undeclared = 1; end        // OK
  initial begin
    $assertoff(0, prop2);                                   // Warning
    expect (@(posedge clk) a) else $display;                // Warning
  end
  assert property (a) begin                                 // OK
endmodule                                                   // Error
