// Tasks disabled from outside, and jumps out of blocks which are disabled
// by another process
module disable5;
  int errors = 0, n = 0, m = 0, k = 0, x = 0, y = 0, z = 0;
  task chk(int i, logic ok);
    if (ok !== 1) begin errors++; $display("FAILED %0d at %0t", i, $time); end
  endtask

  task slow(input int t, output int r);
    #1 r = 1;
    #t r = 2;
    n = n + 1;
  endtask

  task automatic early(input int t);
    int loc = t;
    #1;
    if (loc > 3) return;
    #1 m = m + loc;
  endtask

  task itself;
    #1 k = 1;
    disable itself;
    k = 2;
  endtask

  initial begin
    slow(20, x);
    chk(1, $time == 5 && n == 0);
    slow(2, x);
    chk(2, $time == 8 && n == 1 && x == 2);
    early(5);
    chk(3, $time == 9 && m == 0);
    early(2);
    chk(4, $time == 11 && m == 2);
    itself;
    chk(5, k == 1 && $time == 12);
    for (int i = 0; i < 6; i++) begin : lp
      #1;
      if (i == 1) continue;
      if (i == 4) break;
      y = y + 1;
    end
    chk(6, y == 3 && $time == 17);
    forever begin : fv
      #1 z = z + 1;
      if (z == 3) break;
    end
    chk(7, z == 3 && $time == 20);
    early(1);
    chk(8, m == 2 && $time == 21);
    if (errors == 0) $display("PASSED");
  end

  initial #5 disable slow;
  initial #21 disable early;
  initial #100 begin disable lp; disable fv; end
endmodule
