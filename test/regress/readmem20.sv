// Associative and dynamic arrays and queues loaded from a file
module readmem20_ram #(W = 8);
   bit [W-1:0] mem[bit [31:0]];
endmodule

module readmem20;
   typedef struct packed { logic [3:0] a, b; } pair_t;
   bit [7:0] m[bit [31:0]];
   logic [11:0] w[int];
   pair_t s[int];
   logic [7:0] d[];
   int q[$];
   int fd;
   readmem20_ram u1();
   readmem20_ram #(16) u2();

   initial begin
      fd = $fopen("readmem20.hex", "w");
      $fwrite(fd, "11 2x // comment\n@80000000 33 /* 77 */ 44\n");
      $fclose(fd);
      $readmemh("readmem20.hex", m);
      $display("%p", m);
      $readmemh("readmem20.hex", u1.mem);
      $display("%0d %h", u1.mem.num, u1.mem['h80000001]);
      u2.mem[7] = 16'habcd;
      $readmemh("readmem20.hex", u2.mem, 4);
      $display("%0d %h %h %h", u2.mem.num, u2.mem[4], u2.mem[5], u2.mem[7]);
      $readmemh("readmem20.hex", w, 9, 8);
      $display("%0d %h %h", w.num, w[9], w[8]);
      $readmemh("readmem20.hex", s);
      $display("%0d %h %h", s.num, s[0].b, s[1].a);

      fd = $fopen("readmem20.bin", "w");
      $fwrite(fd, "101 1x\n0110_0001\n");
      $fclose(fd);
      d = new[4];
      $readmemb("readmem20.bin", d);
      $display("%b %b %b %b", d[0], d[1], d[2], d[3]);
      q = '{1, 2, 3, 4};
      $readmemb("readmem20.bin", q, 1);
      $display("%p", q);
   end
endmodule
