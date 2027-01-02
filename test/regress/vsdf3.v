// Delays and limits from an SDF file with $sdf_annotate
`timescale 1ps/1ps
module vsdf3_gate (input a, b, s, output y, z);
  assign y = a & b;
  assign z = a ^ s;
  specify
    (a => y) = (2, 3);
    (b => y) = (2, 3);
    if (s) (a => z) = 4;
    ifnone (a => z) = 5;
    (s => z) = 6;
  endspecify
endmodule

// The clock is delayed by the negative setup time
module vsdf3_ff (input clk, input d, output reg q);
  wire dclk, dd;
  reg bad = 0;
  time t_clk = 0;
  always @(posedge dclk) begin q <= dd; t_clk = $time; end
  specify
    $setuphold(posedge clk, d, 5:10:15, 0, bad,,, dclk, dd);
  endspecify
endmodule

module vsdf3;
  reg a = 0, b = 1, s = 0, clk = 0, d = 0;
  wire n, y, z, y2, z2, q;
  integer errors = 0;
  time t_y = 0, t_z = 0, t_y2 = 0, t_z2 = 0;

  vsdf3_gate u1 (a, b, s, y, z);
  vsdf3_gate u2 (y, b, s, y2, z2);
  vsdf3_ff \f[0] (clk, d, q);

  always @(y) t_y = $time;
  always @(z) t_z = $time;
  always @(y2) t_y2 = $time;
  always @(z2) t_z2 = $time;

  task check (input [8*8-1:0] name, input time got, want);
    if (got !== want) begin
      $display("FAILED %0s: %0d, expected %0d", name, got, want);
      errors = errors + 1;
    end
  endtask

  initial begin
    $sdf_annotate("vsdf3.sdf", vsdf3);

    #1000 a = 1;
    #500;
    check("y rise", t_y, 1010);
    check("z ifnone", t_z, 1040);
    check("y2 rise", t_y2, 1010 + 7 + 2);   // Wire and source delay
    check("z2", t_z2, 1010 + 7 + 5);

    #500 a = 0;      // 2000
    #500;
    check("y fall", t_y, 2020);
    check("y2 fall", t_y2, 2020 + 7 + 3);

    #500 s = 1;      // 3000
    #500 a = 1;      // 3500
    #500;
    check("z cond", t_z, 3530);

    b = 0;           // 4000
    #500;
    check("y b", t_y, 4003 + 100);          // Increment

    // The data may change 20 after the clock edge
    clk = 1;         // 4500
    #15 d = 1;
    #485;
    check("clk", \f[0] .t_clk, 4521);
    if (q !== 1 || \f[0] .bad !== 0) begin
      $display("FAILED flip-flop %b %b", q, \f[0] .bad);
      errors = errors + 1;
    end
    clk = 0;         // 5000
    #500 clk = 1;
    #30 d = 0;       // Inside the window
    #10;
    if (\f[0] .bad === 0) begin
      $display("FAILED no violation");
      errors = errors + 1;
    end

    // Annotated again in the middle of the simulation
    #460 $sdf_annotate("vsdf3.sdf", vsdf3, , , "MAXIMUM", "2.0:2.0:2.0");
    b = 1;           // 6000
    #500;
    check("y again", t_y, 6002 + 100 + 200);
    a = 0;           // 6500
    #500;
    check("y max", t_y, 6540 + 4);

    if (errors == 0)
      $display("PASSED");
    $finish;
  end
endmodule
