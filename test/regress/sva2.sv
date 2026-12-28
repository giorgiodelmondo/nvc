// Words of the assertion language which are used as names in other places

module checker #(parameter P = 1) (input logic a);
  initial #1 if (P == 1 && a !== 1) $display("FAILED -- checker");
endmodule

module let(input logic a, output logic b);
  assign b = a;
endmodule

module sva2;
  logic s = 1, dist, within, until, strong, implies;
  logic [3:0] nexttime;

  task expect(input logic x);
    if (x) $display("expect task");
  endtask

  checker #(2) u1(s);
  checker u2(.a(s));
  let u3(s, dist);
  let u4(.a(dist), .b(within));

  assign until = s & within;
  assign strong = until ? dist : 0;

  initial begin
    nexttime = 4'd5;
    implies = strong;
    #2;
    implies <= nexttime[2] && until;
    #1 expect(strong);
    if (implies === 1 && within === 1 && strong === 1)
      $display("PASSED");
    else
      $display("FAILED");
  end

  final assert (s) else $display("FAILED -- final");
endmodule
