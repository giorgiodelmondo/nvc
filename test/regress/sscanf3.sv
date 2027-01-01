// Formatted input: units of %t, width of %u and %z, numbers
`timescale 1us/1ns
module sscanf3;
  int errors = 0, fd, n, ones;
  real r;
  time t;
  reg [7:0] b;
  reg [31:0] w, w2;
  reg [63:0] d;
  reg [12:0] odd;
  reg [7:0] mem [0:3];
  string s, err;
  reg [8*20:1] name;
  int mcd [30];

`define CHECK(x, y) \
  if ((x) !== (y)) begin \
    errors++; $display("line %0d: got %h expected %h", `__LINE__, x, y); \
  end
`define REAL(x, y) \
  if ((x) > (y) + 1e-9 || (x) < (y) - 1e-9) begin \
    errors++; $display("line %0d: got %f expected %f", `__LINE__, x, y); \
  end

  initial begin
    // Units of the precision by default
    n = $sscanf("2500", "%t", r);
    `CHECK(n, 1)
    `REAL(r, 2.5)
    $timeformat(-3, 2, " ms", 10);
    n = $sscanf("1.234 ms", "%t", r);
    `REAL(r, 1230.0)
    n = $sscanf("-0.5", "%t", r);
    `REAL(r, -500.0)
    n = $sscanf("3.1", "%t", t);
    `CHECK(t, 64'd3100)
    $timeformat(-9, 3, "ns", 10);
    n = $sscanf("1500", "%t", r);
    `REAL(r, 1.5)

    // An exponent without digits is ignored
    r = 7.0;
    n = $sscanf("2.5e+x", "%f", r);
    `CHECK(n, 1)
    `REAL(r, 2.5)
    n = $sscanf("2.5e+1x", "%f", r);
    `CHECK(n, 1)
    `REAL(r, 25.0)
    n = $sscanf("-3.5 4", "%g %d", r, w);
    `CHECK(n, 2)
    `REAL(r, -3.5)

    // The name of the scope takes no input
    n = $sscanf("12", "%m%d", name, w);
    `CHECK(n, 2)
    `CHECK(name, "sscanf3")
    `CHECK(w, 32'd12)

    // Unformatted data
    fd = $fopen("sscanf3.bin", "wb");
    $fwrite(fd, "%u%u%z", 32'h12345678, 32'h9abcdef0, 32'hx1);
    $fclose(fd);
    fd = $fopen("sscanf3.bin", "rb");
    w = '1;
    n = $fscanf(fd, "%12u", w);
    `CHECK(n, 1)
    `CHECK(w, 32'h678)
    n = $fscanf(fd, "%32u%8z", d, w2);
    `CHECK(n, 2)
    `CHECK(d, 64'h9abcdef0)
    `CHECK(w2, 32'h000000x1)
    n = $fscanf(fd, "%u", w);
    `CHECK(n, -1)
    $fclose(fd);

    // The file ends before the variable is full
    fd = $fopen("sscanf3.bin", "wb");
    $fwrite(fd, "abcde");
    $fclose(fd);
    fd = $fopen("sscanf3.bin", "rb");
    n = $fread(mem, fd, 0, 3);
    `CHECK(n, 3)
    odd = 13'bx;
    b = 8'bx;
    n = $fread(odd, fd);
    `CHECK(n, 2)
    `CHECK(odd, 13'h0465)
    n = $fread(b, fd);
    `CHECK(n, 0)
    `CHECK(b, 8'bx)
    n = $rewind(fd);
    n = $fseek(fd, 2, 0);
    d = 64'hx;
    n = $fread(d, fd);
    `CHECK(n, 3)
    `CHECK(d, {24'h636465, 40'hx})
    $fclose(fd);

    // Errors of the last operation
    n = $fopen("no such directory/file", "r");
    `CHECK(n, 0)
    n = $ferror(n, err);
    `CHECK(n != 0 && err != "", 1'b1)
    $display("closed file");
    n = $fgetc(fd);
    `CHECK(n, -1)
    n = $ferror(fd, err);
    `CHECK(n != 0 && err != "", 1'b1)
    n = $ferror(32'h8000_0001, err);
    `CHECK(n, 0)

    // All the channels
    for (int i = 0; i < 30; i++) begin
      mcd[i] = $fopen("sscanf3.txt");
      ones |= mcd[i];
      `CHECK($countones(mcd[i]), 1)
    end
    `CHECK(ones, 32'h7ffffffe)
    n = $fopen("sscanf3.txt");
    `CHECK(n, 0)
    for (int i = 0; i < 30; i++)
      $fclose(mcd[i]);

    // An underscore before the first digit is not part of a real number
    s = "_12.5";
    `REAL(s.atoreal(), 0.0)
    s = "-1_2.5_0";
    `REAL(s.atoreal(), -12.5)

    if (errors == 0) $display("PASSED");
  end
endmodule
