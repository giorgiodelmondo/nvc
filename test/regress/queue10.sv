// Queues in an array of fixed size passed by reference
module queue10;
  typedef int qt[$];
  qt  fixed[2];
  int k = 1;

  function automatic void add(ref qt x, input int n);
    x.push_back(n);
  endfunction

  initial begin
    add(fixed[1], 6);
    add(fixed[0], 7);
    add(fixed[k], 8);
    assert (fixed[0].size() == 1 && fixed[0][0] == 7)
      else $fatal(1, "%p", fixed);
    assert (fixed[1].size() == 2 && fixed[1][1] == 8)
      else $fatal(1, "%p", fixed);
    $display("PASSED");
  end
endmodule
