// Wait for a local variable changed by another process of a fork
class worker;
  int done = 0;
  task run;
    int l = 0;
    fork
      wait (l == 42) done = $time;
      #10 l = 42;
    join
  endtask
endclass

module waitlocal1;
  worker w = new;
  int seen = 0, x = 0;

  task automatic count(output int when);
    int n;
    n = 0;
    when = 0;
    fork
      begin
        wait (n + x == 5);
        when = $time;
      end
      repeat (3) #2 n++;
      #3 x = 2;
    join
  endtask

  initial begin
    fork
      begin
        w.run;
        count(seen);
      end
      #100;
    join_any
    if (w.done == 10 && seen == 16)
      $display("PASSED");
    else
      $display("FAILED %0d %0d", w.done, seen);
    $finish;
  end
endmodule
