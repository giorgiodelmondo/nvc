// Named events of tasks, the forms of an event trigger and the copy of an
// object with an event
module tfevent1;
  int errors = 0;
  `define CHECK(got, want) if ((got) !== (want)) begin errors++; \
    $display("FAILED line %0d: %b /= %b", `__LINE__, got, want); end

  class Base;
    event done;
    int count;

    task fire();
      -> this.done;
    endtask

    task watch();
      @(this.done);
      count++;
    endtask
  endclass

  class Derived extends Base;
    task fire_base();
      -> super.done;
    endtask
  endclass

  int woken = 0, cloned = 0;

  task handshake;
    event step;
    fork
      begin
        @step woken++;
        @step woken++;
      end
      begin
        #1 -> step;
        #1 -> step;
      end
    join
  endtask

  Derived d = new, c;

  initial begin
    handshake;
    `CHECK(woken, 2)
    handshake();
    `CHECK(woken, 4)

    fork
      d.watch();
      #1 d.fire();
    join
    `CHECK(d.count, 1)
    fork
      d.watch();
      #1 d.fire_base();
    join
    `CHECK(d.count, 2)

    c = new d;
    `CHECK(c.count, 2)
    d.count = 5;
    `CHECK(c.count, 2)
    if (errors == 0) $display("PASSED");
  end
endmodule
