// Waiting for a change of an object
module class9;
   int errs = 0;
   `define CHK(x) if (!(x)) begin errs++; $display("FAIL line %0d", `__LINE__); end
   class S;
      event done; event ev[2]; int x; bit f; int q[$]; logic clk = 0;
      static event sev;
      function bit ready(); return x > 5; endfunction
      task waiter(int n); wait (x == n); x = 100 + n; endtask
      task fire(); -> done; endtask
      task w2(); @done; f = 1; endtask
   endclass
   S s = new, s2 = new; int n, order; logic sig = 0; mailbox #(int) mb = new; int dq[$];
   initial begin
      #1 fork s.waiter(3); join_none
      #1 s.x = 3; #0 #0 `CHK(s.x == 103)
      fork begin wait (s.ready() && sig); n = 1; end join_none
      #1 `CHK(n == 0) sig = 1; #1 `CHK(n == 1)
      s.x = 0; n = 0;
      fork begin wait (s.ready() && sig) n = 2; end join_none
      #1 s.x = 6; #1 `CHK(n == 2)
      fork begin @(s.done); n = 3; end begin @s2.done; n = 4; end join_none
      #1 -> s.done; #1 `CHK(n == 3)
      `CHK(!s.done.triggered)
      s2.fire(); `CHK(s2.done.triggered && !s.done.triggered) #1 `CHK(n == 4)
      fork begin wait (s.done.triggered); n = 5; end join_none
      #1 s.fire(); #1 `CHK(n == 5)
      fork s.w2(); join_none
      #1 s.fire(); s.fire(); #0 #0 `CHK(s.f)
      fork begin @(s.x); n = 6; end join_none
      #1 s.x = s.x; #1 `CHK(n == 5) s.x++; #1 `CHK(n == 6)
      fork begin @(posedge s.clk); n = 7; @(negedge s.clk iff s.f); n = 8; end join_none
      #1 s.clk = 1; #1 `CHK(n == 7) s.clk = 0; #1 `CHK(n == 8)
      fork begin wait (s.q.size() == 2); n = 9; end join_none
      #1 s.q.push_back(1); #1 `CHK(n == 8) s.q.push_back(1); #1 `CHK(n == 9)
      fork begin wait (mb.num() > 1); n = 10; end join_none
      #1 mb.put(1); #1 `CHK(n == 9) mb.put(1); #1 `CHK(n == 10)
      fork begin @(s.x or sig); n++; @(s.x, sig); n++; end join_none
      #1 sig = 0; #1 `CHK(n == 11) s.x++; #1 `CHK(n == 12)
      fork begin @(s.ev[1]); n = 13; end join_none
      #1 ->s.ev[0]; #1 `CHK(n == 12) ->s.ev[1]; #1 `CHK(n == 13)
      fork begin @(S::sev); n = 14; end join_none
      #1 ->S::sev; #1 `CHK(n == 14)
      fork begin wait (s == null); n = 15; end join_none
      #1 s = null; #1 `CHK(n == 15)
      // Two processes which wake each other in the same time step
      s = new;
      fork
         begin s.x = 1; wait (s.x == 2); s.x = 3; wait (s.x == 4); n = 16; end
         begin wait (s.x == 1); s.x = 2; wait (s.x == 3); s.x = 4; end
      join
      `CHK(n == 16)
      fork begin wait (s.x == 77); n = 17; end join_none
      #1 disable fork; s.x = 77; #1 `CHK(n == 16)
      fork forever begin wait (s.x == 5); s.x = 0; n++; end join_none
      n = 0; repeat (3) begin #1 s.x = 5; end #1 `CHK(n == 3 && s.x == 0)
      if (errs == 0) $display("PASSED");
      $finish;
   end
endmodule
