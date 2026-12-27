module shortreal1_sub (input shortreal a, output shortreal y);
  assign y = a / 3;
endmodule

module shortreal1;
  shortreal       s = 0.1, y, sum, z;
  real            r, w;
  int             i;
  logic           clk = 0;
  const shortreal K = 0.2;
  parameter shortreal P = 0.1;

  shortreal1_sub u(s, y);

  always_comb sum = s + 1;
  always_ff @(posedge clk) z <= 0.3;
  assign w = s;

  function automatic shortreal third(shortreal x);
    return x / 3;
  endfunction

  task automatic twice(input shortreal a, output shortreal b,
                       ref shortreal c);
    b = a * 2;
    c = c + 1;
  endtask

  initial begin
    #1;
    r = s;
    $display("%.12f %.12f %b", s, r, s == 0.1);
    r = y;
    $display("%.12f %.12f %.12f", r, w, sum);
    r = P;
    $display("%.12f %.12f", r, K);
    clk = 1;
    #1 r = z;
    $display("%.12f", r);
    r = third(0.1);
    $display("%.12f %.12f", r, third(1));

    s = 16777217;               // Needs more bits than there are
    $display("%.1f", s);
    s = 1.5;
    s++;
    s += 0.1;
    $display("%.12f %0d", s, $bits(s));
    i = s;
    $display("%0d %.12f", i, shortreal'(0.7));
    s = 1e300;
    $display("%f", s);

    $display("%h", $shortrealtobits(1.1));
    s = $bitstoshortreal(32'h3f8ccccd);
    $display("%.12f", s);

    z = 0.7;
    twice(0.1, s, z);
    $display("%.12f %.12f", s, z);
  end
endmodule
