// Process handles: kill in a function, scope of the class and conditions
module process15;
  class killer;
    process victim;

    function new(process p);
      victim = p;
      victim.kill();
    endfunction

    static function int stop(process p);
      p.kill();
      return 42;
    endfunction
  endclass

  process   p1, p2;
  mailbox   mbx;
  semaphore sem;
  bit       done1, done2, done3;

  initial begin
    p1 = std::process::self();
    #10 done1 = 1;
  end

  initial begin
    wait (p2);
    #10 done3 = 1;
  end

  initial begin : p
    #1 p2 = process::self();
    #10 done2 = 1;
  end

  function void check;
    if (p1.status() != std::process::KILLED) $fatal(1, "got %0d", p1.status());
    if (p2.status() != process::KILLED) $fatal(1, "got %0d", p2.status());
  endfunction

  initial begin
    killer k;

    if (!(!p2)) $fatal(1, "p2 is not null");
    if (!mbx && !sem) mbx = new;
    if (!mbx || sem || k) $fatal(1, "wrong handles");
    if (k && mbx) $fatal(1, "wrong handles");

    #5;
    k = new(p1);
    if (killer::stop(p2) != 42) $fatal(1, "wrong result");
    if (!(k && mbx)) $fatal(1, "wrong handles");
    check;

    #20;
    if (done1 || done2) $fatal(1, "not terminated");
    if (!done3) $fatal(1, "terminated");
    $display("PASSED");
  end
endmodule
