// A package can have an import of itself
package package41_p;
  localparam int A = 7;
  import package41_p::*;
  import package41_p::A;
  class C;
    int x = A;
  endclass
  localparam int B = A + 1;
endpackage

module package41;
  import package41_p::*;
  initial begin
    automatic C c = new;
    if (c.x == 7 && B == 8) $display("PASSED");
    else $display("FAILED %0d %0d", c.x, B);
  end
endmodule
