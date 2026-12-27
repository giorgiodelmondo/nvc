module index1;
  logic       a;
  wire        b;
  bit         c;
  integer     i;
  logic [1:0] v;
  assign u[1] = 1'b1;         // Error
  initial begin
    a[0] = 1'b1;              // Error
    $display(b[1:0]);         // Error
    $display(c[2 +: 1]);      // Error
    $display(i[1], v[1]);     // OK
  end
endmodule
