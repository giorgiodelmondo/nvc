// Disabling the outermost block of a process cancels the reports of its
// deferred assertions
module defer3;
  int outer, inner, always_count;
  string s;

  function automatic void count(ref int n);
    n++;
  endfunction

  initial begin : b1
    assert #0 (0) else count(outer);
    if (outer == 0)
      disable b1;
    $fatal(1, "not disabled");
  end

  initial begin : b2
    assert #0 (1) $finish;
    disable b2;
  end

  initial begin : b3
    begin : b4
      assert #0 (0) else count(inner);
      disable b4;
    end
    // The first argument is an output
    assert #0 (1) $sformat(s, "%0d", outer + 5);
  end

  always begin : a1
    #1;
    assert #0 (0) else count(always_count);
    if ($time < 3)
      disable a1;
    #10;
  end

  int   errors;
  logic good = 1;

  function void report;
    errors++;
  endfunction

  // Does not wait for a change of the counter
  always_comb assert #0 (good) else report;

  initial #1 good = 0;

  initial begin
    #5;
    if (errors != 1) $fatal(1, "got %0d", errors);
    if (outer != 0) $fatal(1, "got %0d", outer);
    if (inner != 1) $fatal(1, "got %0d", inner);
    if (s != "5") $fatal(1, "got %s", s);
    if (always_count != 1) $fatal(1, "got %0d", always_count);
    $display("PASSED");
    $finish;
  end
endmodule
