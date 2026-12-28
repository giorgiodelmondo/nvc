// Errors for let expressions
module let1;
  int i;
  let mx(a, b) = (a > b) ? a : b;
  let sel(v) = v[1];
  let t(int q) = q + 1;
  let fw(q) = q + later;
  int later;
  initial begin
    i = mx(1);
    i = mx(1, 2, 3);
    i = mx(.c(1), .a(1), .b(2));
    i = sel(i + 1);
    i = t(4);
    i = fw(4);
    mx(1, 2);
  end
endmodule
