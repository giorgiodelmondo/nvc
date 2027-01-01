// A block or task is disabled in every process which executes it
package disallpack;
  class worker;
    task run(int id, int w, output bit alive);
      alive = 0;
      begin : body
        #(w) if (id == 1) disable body;
        #10 alive = 1;
      end
    endtask
  endclass
endpackage

module disallsub(output bit done);
  // The same block in another instance is not stopped
  initial begin : body
    #5 if (disall1.stop) disable body;
    #30 done = 1;
  end
endmodule

module disall1;
  import disallpack::*;
  bit stop = 0;
  bit [7:0] alive = 0;
  int passes = 0, steps = 0, turns = 0;
  time tblock, ttask, tfork;
  wire done;
  disallsub u(done);

  task automatic in_block(int id, int w);
    begin : body
      #(w) if (id == 1) disable body;
      #10 alive[id] = 1;
    end
    passes++;
  endtask

  task automatic in_task(int id, int w);
    #(w) if (id == 1) disable in_task;
    #10 alive[2 + id] = 1;
  endtask

  task automatic in_fork(int id);
    fork : both
      if (id == 1) #7 disable both;
      #20 alive[4 + id] = 1;
    join
  endtask

  task automatic in_loop(int id);
    for (int i = 0; i < 2; i++) begin : turn
      #1 if (id == 1) disable turn;
      #1 turns++;
    end
  endtask

  // The process which started the inner fork has finished
  task automatic in_nested(int id);
    fork : outer
      begin
        fork
          #1 if (id == 1) disable outer;
          #3 alive[6] = 1;
        join_none
      end
      #3 alive[7] = 1;
    join_none
  endtask

  worker w1 = new, w2 = new;
  bit c1, c2;

  initial begin
    fork in_block(1, 5); in_block(0, 8); join
    tblock = $time;
    fork in_task(1, 5); in_task(0, 8); join
    ttask = $time;
    fork in_fork(1); in_fork(0); join
    tfork = $time;
    fork w1.run(1, 5, c1); w2.run(0, 8, c2); join
    for (int i = 0; i < 10; i++) begin : pass
      if (i == 2) disable pass;
      steps++;
    end
    fork in_loop(1); in_loop(0); join
    in_nested(1);
    in_nested(0);
    wait (done);
    if (tblock == 5 && ttask == 10 && tfork == 17 && alive == 0 && !c1
        && !c2 && passes == 2 && steps == 9 && turns == 0)
      $display("PASSED");
    else
      $display("FAILED %0t %0t %0t %b %b%b %0d %0d %0d", tblock, ttask, tfork,
               alive, c1, c2, passes, steps, turns);
  end
endmodule
