// Final procedures when $finish is called in an initialiser and again in
// one of them
module finalsub;
  int n = 3;
  function bit stop();
    $finish;
    return 1;
  endfunction
  bit a = stop();
  int m = n + 4;
endmodule

module finalstop1;
  finalsub u();
  int count = 0;
  initial $display("FAILED");
  final begin
    count++;
    if (u.n == 3 && u.m == 7 && u.a && count == 1)
      $display("PASSED");
    $finish(0);
    $display("FAILED after $finish");
  end
  final $display("FAILED other procedure");
endmodule
