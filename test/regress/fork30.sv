// Forks in functions of a package which are not methods of an object
package fork30_pkg;
  int total;

  function automatic void start(int id, ref int count);
    int twice = id * 2;
    fork
      begin
        #1 total += twice;
      end
    join_none
    count++;
  endfunction

  function automatic int next(int n);
    static int calls;
    calls++;
    fork
      fork
        #(n) total += n;
      join_none
    join_none
    return calls;
  endfunction

  task run;
    start(5, total);
  endtask
endpackage

class fork30_class;
  static int seen[3];

  static function void launch(int id);
    fork
      fork
        #1 seen[id] = id + 1;
      join_none
    join_none
  endfunction
endclass

module fork30_sub;
  import fork30_pkg::*;
  int count;

  initial begin
    start(3, count);
    #1 if (count != 1) $fatal(1, "got %0d", count);
  end
endmodule

module fork30;
  import fork30_pkg::*;

  fork30_sub u1 ();
  fork30_sub u2 ();

  initial begin
    fork30_class::launch(0);
    fork30_class::launch(2);
    if (next(1) != 1) $fatal(1, "wrong result");
    if (next(2) != 2) $fatal(1, "wrong result");
    run;
    #5;
    if (fork30_class::seen[0] != 1) $fatal(1, "got %0d", fork30_class::seen[0]);
    if (fork30_class::seen[1] != 0) $fatal(1, "got %0d", fork30_class::seen[1]);
    if (fork30_class::seen[2] != 3) $fatal(1, "got %0d", fork30_class::seen[2]);
    if (total != 1 + 2 + 10 + 1 + 6 + 6) $fatal(1, "got %0d", total);
    $display("PASSED");
  end
endmodule
