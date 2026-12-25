// The type of comparisons of reals and the realtime and time types
module real15;
  realtime r;
  real     q;
  time     t;
  integer  errors = 0;
  function real half(input real x);
    half = x / 2.0;
  endfunction
  initial begin
    r = 1.5;
    q = r * 2.0;
    if ((q == 3.0) !== 1'b1) begin
      errors = errors + 1; $display("FAIL 1");
    end
    if (((q < 3.0) | (half(r) > 0.5)) !== 1'b1) begin
      errors = errors + 1; $display("FAIL 2");
    end
    if (((q && 1.0) ^ (r || 0.0)) !== 1'b0) begin
      errors = errors + 1; $display("FAIL 3");
    end
    t = -1;   // The time type is unsigned
    if (!(t > 0)) begin
      errors = errors + 1; $display("FAIL 4");
    end
    if (t / 2 !== 64'h7fffffffffffffff) begin
      errors = errors + 1; $display("FAIL 5 %h", t / 2);
    end
    if (errors == 0)
      $display("PASSED");
    else
      $display("FAILED");
  end
endmodule
