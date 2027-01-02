// The specparams of a specify block are visible in the whole module, may be
// used before their declaration and depend on the parameters of the instance
module specparam2_cell #(parameter K = 1) (output wire y, input wire a);
  initial
    if (T1 !== 2*K || first !== 7*K || real_d != 1.5)
      $display("FAILED %m");

  specify
    specparam first = second + K;
    specparam second = 6*K;
    specparam T1 = 2*K, real_d = 1.5;
    specparam PATHPULSE$a$y = (1, 1);
    (a => y) = (T1, T1);
  endspecify

  assign #(T1 + K) y = a;
endmodule

module specparam2;
  reg     a = 0;
  wire    y1, y2;
  integer t1 = 0, t2 = 0;

  specparam2_cell #(1) u1(y1, a);
  specparam2_cell #(5) u2(y2, a);

  always @(y1) if (y1 === 1'b1) t1 = $time;
  always @(y2) if (y2 === 1'b1) t2 = $time;

  initial begin
    #50 a = 1;
    #50;
    // The delay of the assignment is followed by that of the path
    if (t1 !== 50 + 3 && t1 !== 50 + 5) $display("FAILED t1=%0d", t1);
    else if (t2 <= t1) $display("FAILED t2=%0d", t2);
    else $display("PASSED");
  end
endmodule
