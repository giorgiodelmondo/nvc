// A force has priority over a procedural continuous assignment
module assignforce1;
  reg [3:0] q = 0, d = 1, e = 8;
  int errors = 0;

  task check(input [3:0] want);
    #1;
    if (q !== want) begin
      $display("FAILED %0t %0d want %0d", $time, q, want);
      errors++;
    end
  endtask

  initial begin
    assign q = d;
    check(1);
    d = 2;
    check(2);
    force q = 7;
    check(7);
    d = 3;            // Hidden by the force
    check(7);
    assign q = e;     // Replaces the other assign but not the force
    check(7);
    release q;
    check(8);
    e = 9;
    check(9);
    d = 4;            // No longer used
    check(9);
    force q = d + 1;
    check(5);
    d = 5;
    check(6);
    deassign q;       // The force remains
    check(6);
    release q;
    check(6);
    q = 1;
    d = 9;
    e = 10;
    check(1);
    if (errors == 0) $display("PASSED");
  end
endmodule
