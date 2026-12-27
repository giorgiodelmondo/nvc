// Event controls with the edge keyword
module edge4; logic c = 0; logic [1:0] v = 0; int n = 0, m = 0, k = 0, r = 0;
 always @(edge c) n++;  always @(edge v) m++; always @(edge c iff v[1]) k++;
 always @(edge c or posedge v[1]) r++;
 initial begin #1 c = 1; #1 c = 'x; #1 c = 'z; #1 c = 0; #1 v = 2; #1 v = 3; #1 c = 1; #1 v = 1; #1 c = 0; #1
  assert (n == 5 && m == 1 && k == 1 && r == 6); $display("PASSED"); $finish; end
endmodule
