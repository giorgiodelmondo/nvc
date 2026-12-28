// Nonblocking assignments of the current value which still matter
module nba4;
  reg [7:0] a = 1, b = 1, c = 1, d = 1, p = 8'hff, f = 1, g = 1, h = 1;
  reg [7:0] mem [0:3];
  integer errors = 0, ea = 0, eb = 0, ed = 0, i;
  reg go = 0;

  always @(b) eb = eb + 1;
  always @(a) ea = ea + 1;
  always @(d) ed = ed + 1;

  // Another process changes the variable in the same time step
  always @(posedge go) b <= 1;
  always @(posedge go) begin #0 #0 b = 2; end

  task check(input [255:0] what, input [7:0] got, input [7:0] want);
    if (got !== want) begin
      errors = errors + 1;
      $display("FAILED %0s: %h instead of %h", what, got, want);
    end
  endtask

  initial begin
    #1;
    a <= 0; a <= 1;  #1 check("last one wins", a, 1);
    a <= 1; a <= 0;  #1 check("change after skip", a, 0);
    a <= 0; a <= 1; a <= 0; a <= 1; #1 check("many", a, 1);

    eb = 0; go = 1; #1 check("other process", b, 1);
    check("events", eb, 2);

    c <= 1; c = 5; check("before", c, 5); #1 check("blocking after", c, 1);
    c = 5; c <= 5; c = 6; c = 7; #1 check("two changes", c, 5);
    c <= 5; c = 6; c <= 9; #1 check("changed then new", c, 9);
    c <= 9; c = 3; c <= 3; #1 check("changed then same", c, 3);

    ed = 0; d <= 1; d = 1; #1 check("no change", d, 1); check("no events", ed, 0);
    d <= 1; #0 d = 4; #0 d = 8; #1 check("inactive region", d, 1);

    // The region has passed so the assignment has no effect any more
    d <= 1; @(go) ; 
  end

  initial begin
    #30 go = 0; #1;
    // A delayed assignment arrives in the time step of a skipped one
    f = 1; f <= #2 0; #2 f <= 1; #1 check("delayed", f, 1);
    f = 1; f <= #2 0; #1 f <= #1 1; #1 f <= 1; #1 check("delayed two", f, 1);
    f = 1; f <= #2 0; f <= 1; #1 check("delay pending", f, 1); #2 check("delay done", f, 0);

    // Parts of a variable and words of a memory
    p <= 8'hff; p[3:0] = 4'h0; #1 check("part", p, 8'hff);
    p[7:4] <= 4'hf; p = 8'h12; #1 check("part 2", p, 8'hf2);
    p[5] <= 1; p[5:4] = 0; #1 check("bit", p, 8'he2);
    for (i = 0; i < 4; i = i + 1) mem[i] = i;
    i = 2;
    mem[i] <= 2; mem[i] = 8'haa; mem[1] <= 1; #1;
    check("word", mem[2], 2); check("word 1", mem[1], 1);
    mem[i] <= 2; mem[i][3] = 1; #1 check("bit of word", mem[2], 2);

    // Force and release
    g <= 1; force g = 7; #1 check("force", g, 7); release g; #1 check("release", g, 7);
    g = 1; g <= 1; force g = 7; release g; #1 check("force and release", g, 1);

    // The region runs and then the variable is changed at the same time
    h <= 1; go <= 1; @(posedge go) h = 3; #1 check("after the region", h, 3);

    if (errors == 0) $display("PASSED");
    $finish;
  end
endmodule
