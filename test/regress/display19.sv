// Strength of a single bit and unformatted output
module sub (input [3:0] p);
  initial #2 $display("sub %v %v", p[0], p[3]);
endmodule

module display19;
  wire [3:0] w;
  wire [0:1] d;
  logic [3:0] r = 4'b10x1;
  assign (weak1, strong0) w = 4'b10z1;
  assign (pull0, pull1) d = 2'b01;

  sub u (.p(w));

  int fd, c, n;
  logic [39:0] wide, back;
  logic [31:0] word;
  initial begin
    #1;
    $display("%v %v %v %v", w[0], w[1], w[2], w[3]);
    $display("%v %v", d[0], d[1]);
    for (int i = -1; i < 5; i++)
      $display("%0d %v %b %d %h", i, w[i], w[i], w[i], w[i]);
    $display("%b %b", w[1:0], {w[3], w[2]});
    $strobe("strobe %v %b", w[3], w[3]);
    $monitor("monitor %b %b", w[3], d[1]);
    #2;

    fd = $fopen("display19.bin", "wb");
    wide = 40'h1x_0403_02z1;
    $fwrite(fd, "%u%z", wide, wide);
    $fwrite(fd, "%U", 8'h7f);
    $fclose(fd);

    fd = $fopen("display19.bin", "rb");
    n = 0;
    while ((c = $fgetc(fd)) >= 0) begin
      $write("%h ", c[7:0]);
      if (++n % 8 == 0) $write("\n");
    end
    $write("\n%0d bytes\n", n);
    $fclose(fd);

    fd = $fopen("display19.bin", "rb");
    n = $fscanf(fd, "%u%z%u", back, wide, word);
    $display("%0d %h %h %h", n, back, wide, word);
    n = $fscanf(fd, "%u", word);
    $display("%0d", n);
    $fclose(fd);
  end
endmodule
