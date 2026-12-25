`timescale 1ns/1ps

module display2_leaf;
  initial begin : Named
    #2 $display("%m");
    begin : inner
      $display("%m");
    end
  end

  task tsk;
    begin : blk
      $display("%m");
    end
  endtask

  function integer fn;
    input x;
    begin
      $display("%m");
      fn = 1;
    end
  endfunction
endmodule

module display2;
  reg [8*8:1]      st;
  reg [7:0]        h;
  reg signed [7:0] sg;
  reg [69:0]       wide;
  reg              r;
  real             d;
  integer          i;

  wire w, p, q, x;
  assign (weak0, weak1) w = 1'b1;
  pullup (p);
  assign q = 1'b0;
  assign x = 1'b0;
  assign x = 1'b1;
  wire z;

  display2_leaf u1 ();
  display2_leaf U2 ();

  genvar g;
  generate
    for (g = 0; g < 1; g = g + 1) begin : Gen
      display2_leaf l ();
    end
  endgenerate

  initial begin
    // Strings
    st = "ab";
    $display("[%s] [%0s] [%10s] [%-10s]", st, st, st, st);
    $display("<%c%c|%5s|%0s|%-5s>", 65, "B", "abc", "abc", "abc");
    $display("%h %d", "AB", "A");
    $display({"con", "cat %0d"}, 5);

    // Widths
    $display("<%5h|%-5h|%-5d|%05d|%1h|%3b|%0h|%0o>", 8'h0b, 8'h0b, 8'd7,
             8'd7, 12'h0ab, 2'b01, 8'h0, 8'h9);

    // Upper case is the same
    $display("%H %D %B %O %S", 8'hab, 8'hab, 8'hab, 8'hab, "s");

    // Real numbers
    d = 1.5;
    $display("<%.3f|%8.3f|%-8.3f|%08.3f|%e|%12.3e|%g|%G>", d, d, d, d, d, d,
             d, 1e-10);
    $display(d,, sg);
    $display("%f %e", 3, 8'd100);

    // Unknown digits
    h = 8'b1010_xxxx;
    $display("<%h|%o|%d|%b>", h, h, h, h);
    h = 8'b1010_xx00;
    $display("<%h|%o|%d|%b>", h, h, h, h);
    h = 8'bzzzz_x001;
    $display("<%h|%o|%d|%b>", h, h, h, h);
    h = 8'bzz01_z001;
    $display("<%h|%o|%d|%b>", h, h, h, h);
    h = 8'bz;
    $display("<%h|%o|%d|%0d>", h, h, h, h);
    h = 8'bx;
    $display("<%h|%o|%d|%0d>", h, h, h, h);

    // Signed and wide
    sg = -5;
    $display("<%d|%0d|%6d|%-6d|%h>", sg, sg, sg, sg, sg);
    wide = 70'h3f_1234_5678_9abc_def0;
    $display("<%d|%o|%h>", wide, wide, wide);
    wide[65] = 1'bx;
    wide[3] = 1'bz;
    $display("<%d|%o|%h>", wide, wide, wide);

    // Strength
    r = 1;
    #1 $display("%v %v %v %v %v %v", w, p, q, x, z, r);

    // Hierarchical names
    $display("%m");
    #5;
    u1.tsk;
    U2.tsk;
    i = U2.fn(1);

    // Not supported: the argument is skipped
    $display("%u|%0d", 1, 2);
  end
endmodule
