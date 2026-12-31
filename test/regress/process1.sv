// The built-in process class
module process1;
   process p, q, main;
   int     ticks = 0, after = 0, ended = 0;
   logic   go = 0;

   task automatic start(output process r);
      fork
         begin
            r = process::self();
            forever #10 ticks++;
         end
      join_none
      #0;
   endtask

   initial begin
      if (p != null) $display("FAILED: not null");
      main = process::self();
      if (main == null || main != process::self())
         $display("FAILED: self");
      if (main.status() != process::RUNNING) $display("FAILED: running");

      start(p);
      #35 $display("ticks %0d status %s", ticks,
                   p.status() == process::WAITING ? "waiting" : "other");
      p.kill();
      p.kill();   // Has no effect
      #30 $display("ticks %0d status %s", ticks,
                   p.status() == process::KILLED ? "killed" : "other");

      // One branch terminates the other
      fork
         begin
            q = process::self();
            @(posedge go);
            #100 $display("FAILED: not killed");
         end
         begin
            #5 go = 1;
            #5 q.kill();
            #5 $display("%0t: second branch", $time);
         end
      join
      $display("%0t: joined", $time);

      // Wait for the end
      fork
         begin
            q = process::self();
            #20 ended = 1;
         end
      join_none
      #1 q.await();
      $display("%0t: ended %0d finished %b", $time, ended,
               q.status() == process::FINISHED);
      q.await();

      // The children are terminated too
      fork
         begin
            q = process::self();
            fork
               #10 $display("FAILED: child");
            join
         end
      join_none
      #1 q.kill();
      #20;

      // Terminate itself
      fork
         begin
            #1 process::self().kill();
            $display("FAILED: continues");
         end
      join
      $display("%0t: after itself", $time);
      after = 1;
   end

   initial begin
      wait (after);
      #1 if (main.status() != process::FINISHED) $display("FAILED: main");
      q = process::self();
      fork
         #5 if (q.status() == process::KILLED) $display("FAILED: orphan");
      join_none
      #1 q.kill();
      $display("FAILED: initial");
   end

   initial #300 $display("last status %b", q.status() == process::KILLED);
endmodule
