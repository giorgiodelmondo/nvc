// The body of a clocked process does not run again if the last run had no
// effect and nothing it uses has changed

module sub (input clk, input [3:0] d, output reg [3:0] q);
  always @(posedge clk) q <= d;
endmodule

module idle1;
  reg       c1 = 0, c2 = 0, d = 0, en = 0;
  reg       race = 0, same = 0, cont = 0, forced = 0;
  reg [3:0] first = 0, prev = 0, viafn = 4'd2, offset = 0;
  reg [7:0] mem [0:7];
  reg [2:0] wa = 0;
  reg [7:0] wd = 8'h55, rd = 0, part = 0;
  reg [3:0] pd = 0;
  real      x = 0.0, y = 0.0;
  integer   events = 0, i;
  wire [3:0] pq;

  sub u (.clk(c1), .d(pd), .q(pq));

  // Another process gives the variable a new value after this one ran in
  // the same time step
  always @(posedge c1) race <= d;
  always @(posedge c2) if (i == 3 || i == 8) race = 1;

  // Assignment of another process is already queued
  always @(posedge c2) if (i == 5) same <= 1;
  always @(posedge c2) same <= d;

  // The first run only reaches the event control
  always @(posedge c1) first <= 4'd7;

  // Variable with its own state
  always @(posedge c1) begin : counter
    reg [3:0] n;
    if (n === 4'bx)
      n = 0;
    else
      n = n + 1;
    if (n > 5)
      cont <= 1;
  end

  // Reads a signal inside a function
  function [3:0] add (input [3:0] a);
    add = a + offset;
  endfunction
  always @(posedge c1) viafn <= add(4'd2);

  // Different parts of an array are assigned at different times
  always @(posedge c1) begin
    if (en)
      mem[wa] <= wd;
    rd <= mem[wa];
    part[wa] <= 1'b0;
  end

  always @(posedge c1) forced = 0;

  always @(posedge c1) y <= x;

  always @(race) events = events + 1;

  task tick;
    begin
      #5 c1 = 0; c2 = 0;
      #5 c1 = 1; c2 = 1;
      #1;
    end
  endtask

  task check (input ok, input integer n);
    if (!ok) begin
      $display("FAILED %0d at %0t", n, $time);
      $finish;
    end
  endtask

  initial begin
    for (i = 0; i < 8; i = i + 1) begin
      tick;
      check(race === 1'b0, 1);
      check(same === 1'b0, 2);
      check(first === 4'd7, 3);
      check(cont === (i >= 6), 4);
    end
    check(events == 2, 5);   // Glitch in one time step

    d = 1; tick; check(race === 1'b1 && same === 1'b1, 6);
    d = 0; tick; check(race === 1'b0 && same === 1'b0, 7);

    // Inputs of other kinds
    check(viafn === 4'd2, 8);
    offset = 3; tick; check(viafn === 4'd5, 9);
    pd = 9; tick; check(pq === 4'd9, 10);
    x = 1.5; tick; check(y == 1.5, 11);

    // Memory
    check(rd === 8'bx, 12);
    for (i = 10; i < 18; i = i + 1) begin
      wa = i - 10; wd = i; en = 1; tick;
      en = 0; tick; check(rd === i, 13);
      tick; check(rd === i, 14);
    end
    mem[7][3:0] = 4'hf; tick; check(rd === 8'h1f, 15);
    part = 8'hff; wa = 2; tick; tick; check(part === 8'hfb, 16);
    part[2] = 1'bx; tick; check(part === 8'hfb, 17);

    // Changes made from outside
    force forced = 1; tick; tick; check(forced === 1'b1, 18);
    release forced; #1 check(forced === 1'b1, 19);
    tick; check(forced === 1'b0, 20);
    u.q = 4'd1; #1 check(pq === 4'd1, 21);
    tick; check(pq === 4'd9, 22);

    // Busy for a long time, then idle, then changed by another process
    for (i = 100; i < 300; i = i + 1) begin
      d = i; tick; check(race === d, 23);
    end
    for (i = 300; i < 400; i = i + 1) begin
      tick; check(race === 1'b1, 24);
    end
    d = 0;
    for (i = 400; i < 500; i = i + 1) begin
      tick; check(race === 1'b0, 25);
    end
    events = 0; i = 3; tick; check(race === 1'b0 && events == 2, 26);

    $display("PASSED");
    $finish;
  end
endmodule
