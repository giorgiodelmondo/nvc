module plusargs1;
  reg [31:0] v; integer i; reg [7:0] b; reg [99:0] h; real r; reg [8*10:1] s; reg [8*8:1] n; reg signed [63:0] l;
  initial begin
    if ($test$plusargs("VERB")) $display("verbose");
    if ($test$plusargs("OSE")) $display("FAILED 1");
    if (!$value$plusargs("N=%d", i)) i = 5; $display("%0d", i);
    if ($value$plusargs("NEG=%0d", l)) $display("%0d", l);
    if ($value$plusargs("H=%h", h)) $display("%h", h);
    if ($value$plusargs("H=%x", b)) $display("%h", b);
    if ($value$plusargs("O=%o", v)) $display("%o", v);
    if ($value$plusargs("B=%b", b)) $display("%b", b);
    if ($value$plusargs("R=%f", r)) $display("%f", r);
    if ($value$plusargs("R=%e", i)) $display("%0d", i);
    if ($value$plusargs("S=%s", s)) $display("[%0s] [%s]", s, s);
    if ($value$plusargs("EMPTY=%d", i)) $display("e %0d", i);
    if ($value$plusargs("EMPTY=%s", s)) $display("e [%0s]", s);
    if ($value$plusargs("BAD=%d", b)) $display("bad %b", b);
    n = "S="; if ($value$plusargs({n, "%s"}, s)) $display("var");
    if ($value$plusargs("NONE=%d", i)) $display("FAILED 2");
    $display("i=%0d", i);
    if ($test$plusargs("CHECK") && i === 0) $display("PASSED");
  end
endmodule
