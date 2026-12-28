// Let expressions outside of assertions
module let1;
  parameter W = 3;
  int g = 5;
  let mx(a, b) = (a > b) ? a : b;
  let inc(x, by = 1) = x + by;
  let two = g * 2;
  let top3(x) = mx(x, g) + W;
  let sel(v, i) = v[i];
  let hi(v) = v[7:4];
  let nm(x) = $bits(x);
  logic [7:0] v = 8'hA5;
  logic [3:0] a4 = 15, b4 = 1;
  logic [4:0] s5;
  wire [7:0] w = mx(v, 8'h10);
  function int f(int k);
    let dbl(q) = q + q;
    return dbl(k) + two;
  endfunction
  initial begin
    #1;
    $display("%0d %0d %0d %0d", mx(3, 7), inc(4), inc(4, 3), inc(.by(9), .x(1)));
    $display("%0d %0d %b %h %0d", two, top3(2), sel(v, 2), hi(v), nm(v));
    s5 = inc(a4, b4);
    $display("%0d %h %0d", s5, w, f(3));
    begin
      automatic int g = 100;
      $display("%0d", two);
    end
    g = 6;
    if (mx(g, 5) == 6) $display("%0d", mx(mx(1, g), two));
    assert (two == 12);
    for (int i = 0; i < 3; i++) $write("%0d ", mx(i, 1));
    $display("");
  end
endmodule
