// Hierarchical names of the variables in named blocks and tasks
module unit;
  initial begin : count
    integer n;
    event ping;
    n = 0;
    forever begin
      @(ping);
      n = n + 1;
    end
  end

  task add(input int a);
    integer total;
    total = a + 10;
  endtask

  initial fork : par
    reg [3:0] q;
    q = 4'h9;
  join

  for (genvar g = 0; g < 2; g++) begin : gen
    initial begin : inner
      begin : a
        struct packed { logic [3:0] hi, lo; } s;
        s = 8'h30 + g;
      end
      begin : b
        struct packed { logic [3:0] hi, lo; } s;
        s = 8'h50 + g;
      end
    end
  end
endmodule

module hierlocal1;
  int errors = 0, changes = 0;
  `define CHECK(got, want) if ((got) !== (want)) begin errors++; \
    $display("FAILED line %0d: %b /= %b", `__LINE__, got, want); end

  unit u0();
  unit u1();

  always @(late.v) changes++;

  initial begin
    #1 -> u0.count.ping;
    #1 -> u0.count.ping;
    #1 -> u1.count.ping;
    #1;
    `CHECK(u0.count.n, 2)
    `CHECK(u1.count.n, 1)
    u1.count.n = 40;
    -> u1.count.ping;
    #1;
    `CHECK(hierlocal1.u1.count.n, 41)

    u0.add(5);
    u1.add(6);
    `CHECK(u0.add.total, 15)
    `CHECK(u1.add.total, 16)
    `CHECK(u0.par.q, 4'h9)

    `CHECK(u0.gen[1].inner.a.s, 8'h31)
    `CHECK(u0.gen[1].inner.b.s.hi, 4'h5)
    `CHECK(u1.gen[0].inner.b.s, 8'h50)

    `CHECK(late.v, 7)
    `CHECK(hierlocal1.late.v, 7)
    `CHECK(late.start, 3)
    `CHECK(changes, 2)
    if (errors == 0) $display("PASSED");
    $finish;
  end

  initial begin : late
    integer v;
    static int start = 3;
    v = start;
    #2 v = 7;
  end
endmodule
