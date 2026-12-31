// A finish address which is outside the memory
module readmem3;
  logic [7:0] r [4][3:0];
  logic [7:0] q [0:3];
  integer f;
  initial begin
    f = $fopen("readmem3.hex", "w");
    $fwrite(f, "@6 11 22 33\n@0 a b\n");
    $fclose(f);
    r = '{default: '{default: 0}};
    $readmemh("readmem3.hex", r, 0, 15);
    $display("%h %h %h %h %h %h %h", r[1][2], r[1][3], r[2][0], r[2][1],
             r[0][0], r[0][1], r[3][3]);
    f = $fopen("readmem3.hex", "w");
    $fwrite(f, "1 2 3 4 5\n");
    $fclose(f);
    $readmemh("readmem3.hex", q, 0, 7);
    $display("%h %h", q[0], q[3]);
    $readmemh("readmem3.hex", q, 5, 7);
    $readmemh("readmem3.hex", r, 1, 16);
    $display("%h %h", r[1][0], r[2][0]);
  end
endmodule
