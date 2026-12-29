// Bounded mailbox, semaphore and event
module mailbox2; mailbox #(int) m=new(2); semaphore s=new(1); event e; int
   r[$]; int x; initial begin for(int i=0;i<5;i++) m.put(i); end
initial begin #1; if (m.num!=2) $display("FAILED 1"); if (m.try_put(9))
   $display("FAILED 2"); repeat(5) begin m.get(x); r.push_back(x); end if
   (r.sum!=10||r[4]!=4) $display("FAILED 3"); if (m.try_get(x))
   $display("FAILED 4"); m.put(7); m.peek(x); if (x!=7||m.num!=1)
   $display("FAILED 5");
 s.get; if (s.try_get) $display("FAILED 6"); fork begin s.get(2); x=99; end
    begin #2 s.put(1); #2 s.put; end join if (x!=99||$time!=5)
    $display("FAILED 7 %0t",$time); fork begin wait(e.triggered); x=1; end
    ->e; join if (x!=1) $display("FAILED 8"); $display("PASSED"); end
    endmodule
