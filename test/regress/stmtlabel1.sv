// A statement label is the name of a block around the statement
module stmtlabel1;
  int errors = 0, n = 0, m = 0;
  int list [4] = '{1, 2, 3, 4};
  string path;
  `define CHECK(got, want) if ((got) !== (want)) begin errors++; \
    $display("FAILED line %0d: %b /= %b", `__LINE__, got, want); end

  initial begin
    first: if (n == 0) begin
      n = 1;
      disable first;
      n = 2;
    end
    `CHECK(n, 1)

    rows: for (int i = 0; i < 4; i++)
      cols: foreach (list[j]) begin : body
        static int last;
        last = 10 * i + list[j];
        m++;
        if (j == 1) disable cols;
        if (i == 2) disable rows;
      end
    `CHECK(m, 5)
    `CHECK(stmtlabel1.rows.cols.body.last, 21)

    inner: repeat (3) begin : part
      n++;
      disable part;
      n = 100;
    end
    `CHECK(n, 4)

    guard: assert (n == 4) begin : action
      $sformat(path, "%m");
      disable guard;
      n = 0;
    end
    `CHECK(n, 4)
    if (path != "stmtlabel1.guard.action") begin
      errors++;
      $display("FAILED %s", path);
    end

    // The same name in the actions of two assertions
    pos: assert (n > 0) begin : result reg [3:0] v; v = 1; end
    neg: assert (n < 9) begin : result reg [3:0] v; v = 2; end
    `CHECK(pos.result.v, 4'd1)
    `CHECK(neg.result.v, 4'd2)

    for (int i = 0; i < 2; i++) begin
      plain: assert (i < 2);
      call: n = n + 1;
    end
    `CHECK(n, 6)
    if (errors == 0) $display("PASSED");
  end
endmodule
