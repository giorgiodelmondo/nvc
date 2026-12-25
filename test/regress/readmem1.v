// Files read by $readmemh and $readmemb: comments, addresses, ranges
module sub;
  reg [7:0] m[0:3];
endmodule
module readmem1;
  reg [7:0] a[0:7];
  reg [7:0] d[7:0];
  reg [99:0] w[1:4];
  reg [7:0] big[16:31];
  reg [7:0] md[0:1][2:0];
  sub u();
  integer f, i;
  task mk(input integer n);
    begin
      f = $fopen("readmem1_in.txt", "w");
      case (n)
        0: $fwrite(f, "// c\n01 02 /* x\n y */ 0_3\n@5 xz 1x\n");
        1: $fwrite(f, "1 2 3\n");
        2: $fwrite(f, "1 2 3 4 5 6 7 8 9 a\n");
        3: $fwrite(f, "@8 1\n");
        4: $fwrite(f, "1 g\n");
        5: $fwrite(f, "f_00112233_44556677_8899aabb 1\n2 x");
        6: $fwrite(f, "0101 1x0z_1111\n");
      endcase
      $fclose(f);
    end
  endtask
  task show; begin for (i=0;i<8;i=i+1) $write(" %h", a[i]); $display; end endtask
  initial begin
    mk(0); $readmemh("readmem1_in.txt", a); show;
    mk(1); $readmemh("readmem1_in.txt", a); show;
    $readmemh("readmem1_in.txt", a, 5); show;
    $readmemh("readmem1_in.txt", a, 4, 2); show;
    mk(2); $readmemh("readmem1_in.txt", a); show;
    mk(3); $readmemh("readmem1_in.txt", a); show;
    mk(4); $readmemh("readmem1_in.txt", a); show;
    mk(1); $readmemh("readmem1_in.txt", d, 0, 2); $display("%h %h %h %h", d[0],d[1],d[2],d[3]);
    mk(5); $readmemh("readmem1_in.txt", w); $display("%h %h %h %h", w[1],w[2],w[3],w[4]);
    mk(6); $readmemb("readmem1_in.txt", u.m, 1, 2); $display("%b %b", u.m[1], u.m[2]);
    mk(1); $readmemh("readmem1_in.txt", big, 16, 18); $display("%h %h", big[16], big[18]);
    $writememh("readmem1_out.txt", w); $readmemh("readmem1_out.txt", w); $display("%h %h", w[1],w[4]);
    $writememb("readmem1_out.txt", a, 7, 0); $readmemb("readmem1_out.txt", d, 7,0); $display("%h %h", d[7],d[0]);
    $readmemh("readmem1_in.txt", a, 9);
    for (i = 0; i < 6; i = i + 1) md[i / 3][i % 3] = 8'h20 + i;
    $writememh("readmem1_out.txt", md);
    $readmemh("readmem1_out.txt", big, 16, 21);
    for (i = 16; i < 22; i = i + 1) $write(" %h", big[i]);
    $display;
    $readmemh("readmem1_out.txt", md, 1, 0);
    $display("%h %h %h %h", md[0][0], md[0][2], md[1][0], md[1][2]);
  end
endmodule
