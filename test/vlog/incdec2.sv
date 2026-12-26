module incdec2;
  int i, a [0:3];
  wire [31:0] w;
  assign w = i++;
  always @(posedge i++) ;
  initial begin
    a[i++]++;
    a[--i] += 1;
    a[i++] = 1;
  end
endmodule
