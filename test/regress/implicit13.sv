// The connection .* may be given when all the ports are connected
module inv(input a, output b);
  assign b = !a;
endmodule

module none;
  bit done;
  initial done = 1;
endmodule

module implicit13;
  logic a = 0;
  wire b, c;
  inv u(.a(a), .b(b), .*);
  inv v(.*, .b(c));
  none w(.*);
  initial begin
    #1;
    if (b !== 1 || c !== 1 || !w.done) $fatal(1, "%b %b", b, c);
    $display("PASSED");
  end
endmodule
