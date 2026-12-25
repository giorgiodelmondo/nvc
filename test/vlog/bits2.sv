class c; endclass

module bits2;
  c x;
  logic [1:0] a;
  int i;
  initial begin
    i = $bits(a, a);       // Error
    i = $bits(string);     // Error
    i = $bits(x);          // Error
    i = $bits();           // Error
  end
endmodule
