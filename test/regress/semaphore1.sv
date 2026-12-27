module semaphore1;
  semaphore s = new(1), k = new(2), none;

  task automatic worker(int id);
    k.get();
    $display("%0t start %0d", $time, id);
    #10 $display("%0t end %0d", $time, id);
    k.put();
  endtask

  initial begin
    $display("%b %b", none == null, s != null);
    $display("%0d", s.try_get(2));
    s.get;
    $display("%0d", s.try_get());
    s.put(3);
    $display("%0d %0d", s.try_get(3), s.try_get(0));

    fork
      begin #1 s.get(3); $display("%0t three", $time); s.put(3); end
      begin #2 s.get(1); $display("%0t one", $time); s.put(1); end
      begin #3 s.put(1); #1 s.put(2); end
    join

    fork
      worker(1);
      worker(2);
      worker(3);
    join
    $display("%0t done", $time);
    none.get();
    $display("never");
  end
endmodule
