// Compare with other ways to store the same values in a small heap
module assoc7;
  int      a[int], b[int];
  string   s[string];
  int      n[string][int];
  int      q[int][$];
  int      ref_val[256];
  bit      ref_has[256];
  int      seed = 1;

  function automatic int next();
    seed = seed * 1664525 + 1013904223;
    return (seed >> 8) & 255;
  endfunction

  function automatic void check(int m[int]);
    int count = 0, last = -1;
    foreach (m[i]) begin
      assert (i > last) else $fatal(1, "wrong order");
      assert (ref_has[i] && ref_val[i] == m[i]) else $fatal(1, "wrong value");
      last = i;
      count++;
    end
    assert (count == m.num()) else $fatal(1, "wrong size");
    foreach (ref_has[i]) begin
      assert (m.exists(i) == ref_has[i]) else $fatal(1, "exists");
    end
  endfunction

  initial begin
    for (int i = 0; i < 20000; i++) begin
      automatic int k = next();
      automatic string t = $sformatf("%0d", k);
      if (next() < 150) begin
        a[k] = i;
        ref_val[k] = i;
        ref_has[k] = 1;
      end
      else begin
        a.delete(k);
        ref_has[k] = 0;
      end

      s[t] = {t, "x"};
      n[t.substr(0, 0)][k]++;
      q[k].push_back(i);
      if (q[k].size() > 5)
        q.delete(k);

      if (i % 1000 == 999) begin
        b = a;
        a[1000] = 1;
        check(b);
        a.delete(1000);
        check(a);
        #1;
      end
    end

    assert (s.num() == 256);
    foreach (s[i]) assert (s[i] == {i, "x"});

    begin
      automatic int total = 0;
      foreach (n[i, j]) total += n[i][j];
      assert (total == 20000) else $fatal(1, "total %0d", total);
    end

    // Longer than one part of the sorted list
    a.delete();
    for (int i = 0; i < 5000; i++)
      a[(i * 7919) % 5000] = i;
    begin
      automatic int k, expect_key = 0;
      assert (a.first(k));
      do begin
        assert (k == expect_key);
        expect_key++;
      end while (a.next(k));
      assert (expect_key == 5000);
      assert (a.last(k) && k == 4999);
      while (a.num() > 10) begin
        assert (a.prev(k));
        a.delete(k + 1);
      end
      assert (k == 9);
    end
    $display("PASSED");
  end
endmodule
