// More than one condition of a unique if is true
module uniqueif1;
  class item;
    int v;
  endclass

  logic [1:0] s = 0;
  int calls = 0;
  item none;

  function automatic int count(int v);
    calls++;
    return v;
  endfunction

  initial begin
    $display("start");
    unique if (count(1)) $display("one"); else if (count(1)) $display("two");
    $display("calls %0d", calls);
    #1;
    unique0 if (s == 0) $display("three"); else if (s < 2) $display("four");
    #1;
    unique if (s == 0) $display("five"); else if (count(0)) $display("six");
    else $display("seven");
    #1;
    unique if (none == null) $display("null");
    else if (none.v == 1) $display("object");
    #1;
    unique if (s == 1) $display("eight"); else if (s == 2) $display("nine");
  end
endmodule
