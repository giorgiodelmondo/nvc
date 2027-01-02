// The descendants of a process which has finished can still be terminated
module process16;
  process a, b, c, s;
  int n[6];

  // The process which finishes first has no handle in between
  initial begin
    s = process::self();
    fork
      begin
        a = process::self();
        fork
          begin
            fork
              #10 n[0]++;
              begin
                b = process::self();
                fork
                  #10 n[1]++;
                join_none
              end
            join_none
          end
          #10 n[2]++;
        join_none
      end
      begin
        c = process::self();
        fork
          #10 n[3]++;
        join_none
      end
    join_none
    // Ends here while the others go on
  end

  initial begin
    fork
      #10 n[4]++;
    join_none
  end

  initial begin
    #1;
    if (a.status() != process::FINISHED || b.status() != process::FINISHED
        || s.status() != process::FINISHED)
      $display("FAILED status");
    a.kill();
    if (a.status() != process::FINISHED) $display("FAILED status of a");
    b.kill();
    #1 c.kill();
    #20;
    if (n[0] != 0 || n[1] != 0 || n[2] != 0 || n[3] != 0 || n[4] != 1)
      $display("FAILED %p", n);
    s.kill();
    fork
      begin
        s = process::self();
        fork #10 n[5]++; join_none
        #1;
      end
      begin
        #2 s.kill();
      end
    join
    #20 if (n[5] != 0) $display("FAILED n5");
    $display("PASSED");
  end
endmodule
