module vreal2_sub (input real a, input int n, output real y, output logic [7:0] i);
  assign y = a * 2;
  assign i = a;
endmodule

module vreal2;
  real        a, y, z, w;
  logic [7:0] i, v = 3;

  vreal2_sub u1 (.a(a), .n(a), .y(y), .i(i));
  vreal2_sub u2 (.a(v), .n(1), .y(z), .i());

  assign w = v + 0.5;

  initial begin
    a = 1.5;
    #1;
    if (y != 3.0 || i != 2 || z != 6.0 || w != 3.5) begin
      $display("FAILED %f %0d %f %f", y, i, z, w);
      $finish;
    end
    a = 2.25;
    v = 4;
    #1;
    if (y != 4.5 || i != 2 || z != 8.0 || w != 4.5 || u1.n != 2) begin
      $display("FAILED %f %0d %f %f", y, i, z, w);
      $finish;
    end
    $display("PASSED");
    $finish;
  end
endmodule
