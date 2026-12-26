// Arithmetic right shift of vectors over 64 bits
module vasr1;
  reg signed [99:0]  a;
  reg signed [127:0] b;
  reg signed [191:0] c;
  reg signed [64:0]  d;
  integer            k, i, errors;
  reg [191:0]        want;

  task check(input integer line, input integer k, input [191:0] got,
             input [191:0] want);
    if (got !== want) begin
      $display("line %0d: shift %0d: got %b but expected %b", line, k,
               got, want);
      errors = errors + 1;
    end
  endtask

  task test;
    for (k = 0; k < 200; k = k + 1) begin
      want = 0;
      for (i = 0; i < 100; i = i + 1)
        want[i] = i + k < 100 ? a[i + k] : a[99];
      a = a >>> k;
      check(`__LINE__, k, {a}, want);
      a = {want[99:0]};
      for (i = 0; i < 128; i = i + 1)
        want[i] = i + k < 128 ? b[i + k] : b[127];
      check(`__LINE__, k, {b >>> k}, want);
      for (i = 0; i < 192; i = i + 1)
        want[i] = i + k < 192 ? c[i + k] : c[191];
      check(`__LINE__, k, c >>> k, want);
      want = 0;
      for (i = 0; i < 65; i = i + 1)
        want[i] = i + k < 65 ? d[i + k] : d[64];
      check(`__LINE__, k, {d >>> k}, want);
    end
  endtask

  initial begin
    errors = 0;

    a = 100'h923456789abcdef0123456789;
    b = 128'h923456789abcdef01234567890abcdef;
    c = 192'hc23456789abcdef01234567890abcdef0123456789abcdef;
    d = 65'h1_0000_0000_8000_0001;
    test;

    a = 100'h123456789abcdef0123456789;
    b = 128'h123456789abcdef01234567890abcdef;
    c = 192'h423456789abcdef01234567890abcdef0123456789abcdef;
    d = 65'h0_8000_0000_8000_0001;
    test;

    a = 100'bx1z0;
    b = {8'b0101xz01, 120'h55};
    c = {8'bx101xz01, 184'h55};
    d = {1'bz, 64'h55};
    test;

    if (errors == 0)
      $display("PASSED");
    else
      $display("FAILED: %0d errors", errors);
  end
endmodule
