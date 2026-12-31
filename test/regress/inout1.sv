// The value of an inout argument is copied in when a static task is called
interface inout1_if;
  task incr(inout int x);
    #1 x = x + 1;
  endtask
endinterface

package inout1_pack;
  task incr(inout int x, inout logic [3:0] y);
    #1 x = x + 1;
    y = y + 1;
  endtask
endpackage

module inout1;
  import inout1_pack::*;

  logic       clk = 0;
  int         a = 1, b = 3, c = 5, d = 7, e = 9, f = 11;
  logic [7:0] addr = 2;
  logic [3:0] g = 4;
  int         q[$] = '{1, 2};
  int         arr[2] = '{10, 20};
  string      s = "ab";
  inout1_if   u();

  task late(inout int x);
    #1 x = x + 1;
  endtask

  task twice(inout int x);
    x = x + 2;
  endtask

  task outer(inout int x);
    twice(x);
  endtask

  task burst(inout logic [7:0] ad, input int n);
    repeat (n) begin
      @(posedge clk);
      ad = ad + 1;
    end
  endtask

  task waits(inout int x);
    wait (1);
    x = x * 2;
  endtask

  // The variable of the caller changes only when the task returns
  task grow(inout int x[$], inout int y[2], inout string z);
    x.push_back(3);
    x[0] = 100;
    y[1]++;
    z = {z, "c"};
    #2;
  endtask

  // An output argument of a static task keeps its value between calls
  task count(output int n);
    #1 n = n + 1;
  endtask

  task automatic auto(inout int x);
    #1 x = x + 1;
  endtask

  always #5 clk = ~clk;

  initial begin
    late(a);
    assert (a == 2) else $fatal(1, "late %0d", a);
    late(a);
    assert (a == 3) else $fatal(1, "late %0d", a);
    late(b);
    assert (b == 4) else $fatal(1, "late %0d", b);
    outer(b);
    assert (b == 6) else $fatal(1, "outer %0d", b);
    burst(addr, 3);
    assert (addr === 5) else $fatal(1, "burst %0d", addr);
    waits(c);
    assert (c == 10) else $fatal(1, "waits %0d", c);
    u.incr(d);
    assert (d == 8) else $fatal(1, "interface %0d", d);
    incr(e, g);
    assert (e == 10 && g === 5) else $fatal(1, "package %0d %0d", e, g);
    auto(f);
    assert (f == 12) else $fatal(1, "automatic %0d", f);

    fork
      grow(q, arr, s);
      begin
        #1 assert (q.size() == 2 && q[0] == 1) else $fatal(1, "early %p", q);
        assert (arr[1] == 20 && s == "ab") else $fatal(1, "early %p %s", arr, s);
      end
    join
    assert (q.size() == 3 && q[0] == 100 && q[2] == 3) else $fatal(1, "queue %p", q);
    assert (arr[0] == 10 && arr[1] == 21) else $fatal(1, "array %p", arr);
    assert (s == "abc") else $fatal(1, "string %s", s);

    // The argument of the task and the variable are not the same queue
    q[1] = 55;
    grow(q, arr, s);
    assert (q.size() == 4 && q[1] == 55 && s == "abcc") else $fatal(1, "queue %p", q);

    count(a);
    assert (a == 1) else $fatal(1, "count %0d", a);
    count(a);
    assert (a == 2) else $fatal(1, "count %0d", a);

    $display("PASSED");
    $finish;
  end
endmodule
