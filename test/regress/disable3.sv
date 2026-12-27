// Blocks disabled by other processes
module disable3;
  int n = 0, m = 0, k = 0, w = 0, q = 0, z = 0;
  bit clk = 0;
  `define CHECK(c) if (!(c)) $fatal(1, "line %0d: n=%0d m=%0d k=%0d w=%0d q=%0d z=%0d", `__LINE__, n, m, k, w, q, z);

  // The block follows the statement
  initial #7 disable later;
  initial begin : later
    #5 m = 1;
    #5 m = 2;
  end

  // Starts again after it was terminated
  always begin
    begin : worker
      #3 w = w + 1;
      #100 w = w + 1000;
    end
    q = q + 1;
    #1;
  end

  initial begin
    #10 disable worker;
    #10 disable worker;
  end

  // Time limit inside a task, with local variables
  task automatic limited(input int length, input int limit, output int r);
    int x = 1;
    fork
      begin : work
        #(length) x = 2;
        disable timer;
      end
      begin : timer
        #(limit) x = 3;
        disable work;
      end
    join
    r = x;
  endtask

  for (genvar i = 0; i < 2; i++) begin : g
    int r = 0;
    initial begin : b
      #20 r = 1;
    end
    if (i == 1) begin : c
      initial #10 disable b;
    end
  end

  initial begin
    int r;
    fork
      begin : slow
        #5 n = n + 1;
      end
      begin
        #2 disable slow;
        n = n + 10;
      end
    join
    `CHECK(n == 10 && $time == 2)
    disable slow;     // Not active
    // With processes of its own
    fork
      begin : tree
        fork
          #1 k = k + 1;
          #4 k = k + 10;
        join
        k = k + 100;
      end
      #3 disable tree;
    join
    `CHECK(k == 1 && $time == 5)
    limited(4, 2, r);
    `CHECK(r == 3 && $time == 7)
    limited(2, 4, r);
    `CHECK(r == 2 && $time == 9)
    // Named fork
    fork
      fork : both
        #1 z = z + 1;
        #5 z = z + 10;
      join
      #2 disable both;
    join
    `CHECK(z == 1 && $time == 11)
    #30;
    `CHECK(m == 1)
    `CHECK(w == 3 && q == 2)
    `CHECK(g[0].r == 1 && g[1].r == 0)
    $display("PASSED");
    $finish;
  end
endmodule
