// A delayed non-blocking assignment happens in the NBA region of its time:
// 1800-2017 section 4.4.2.4 and section 10.4.2
module nbdelay1;
  logic       clk = 0, q = 0, q2 = 1'bx;
  logic [3:0] d = 0, s = 0;
  int         v = 0, x = 0, k = 0, h = 0;
  int         j [4];
  int         ix;
  logic [7:0] p = 0, r = 0;
  logic       wd = 0;
  wire        w;
  event       ev;

  // Clock to output delays equal to half and to the whole period
  always #5 clk = ~clk;
  always @(posedge clk) begin
    q <= #5 1'b1;
    d <= #10 d + 1;
    s <= d;
  end
  always @(negedge clk) q2 <= q;

  initial begin
    #12 $display("q=%b q2=%b", q, q2);
    #34 $display("q=%b q2=%b d=%0d s=%0d", q, q2, d, s);
    $finish;
  end

  // After the active and the inactive region
  initial begin
    v <= #3 1;
    #3 $display("active v=%0d", v);
    #0 $display("inactive v=%0d", v);
    @(v) $display("changed v=%0d at %0d", v, $time);
  end

  // In the order the assignments were executed
  initial begin
    k <= #4 1;
    #4 k <= 2;
    #1 $display("k=%0d", k);
  end

  // Wins over a blocking assignment of the same time
  initial begin
    h <= #20 3;
    #20 h = 9;
    #0 $display("h=%0d", h);
    #1 $display("h=%0d", h);
  end

  // The index is evaluated when the assignment is executed
  initial begin
    ix = 2;
    j[ix] <= #22 5;
    ix = 3;
    #22 $display("j=%0d", j[2]);
    #1 $display("j=%0d %0d", j[2], j[3]);
  end

  // Parts written while the assignment to the whole is pending
  initial begin
    #24 p <= 8'hff;
    r <= #2 8'hff;
    p[3:0] = 4'h5;
    #0 $display("p=%h", p);
    #1 $display("p=%h", p);
    #1 r[3:0] = 4'h5;
    #0 $display("r=%h", r);
    #1 $display("r=%h", r);
  end

  // Through a net
  assign w = wd;
  initial begin
    wd <= #28 1;
    #28 $display("w=%b", w);
    #0 $display("w=%b", w);
    #1 $display("w=%b", w);
  end

  // Named events
  initial begin
    ->> #30 ev;
    x <= #31 1;
    #31 x = 7;
  end
  always @(ev) $display("event at %0d", $time);
  always @(x) $display("x=%0d at %0d", x, $time);
endmodule
