// A value whose strength is highz0 or highz1 leaves the net undriven
module strength3;
  reg         d;
  reg  [3:0]  v;
  reg  [99:0] w;
  wire a, b, c, e, f, h;
  wire [3:0]  va, vb, vc;
  wire [99:0] wa, wb;
  wire [3:0]  n, na;
  integer     errors;

  assign (strong1, highz0) a = d;
  assign (highz1, strong0) b = d;
  pullup (c);
  assign (highz1, strong0) c = d;          // Open drain
  buf  (strong1, highz0) (e, d);
  not  (highz1, strong0) (f, d);
  wire (strong1, highz0) #2 g = d;         // With a delay
  pulldown (h);
  assign (strong1, highz0) h = d;

  assign (strong1, highz0) va = v;
  assign (highz1, strong0) vb = v;
  assign (strong1, highz0) vc = v;
  assign (highz1, strong0) vc = ~v;
  assign (strong1, highz0) wa = w;
  assign (highz1, strong0) wb = w;
  assign n = v;
  assign (strong1, highz0) na = n;         // A copy of another net

  task check(input ok, input integer nth);
    if (!ok) begin
      $display("check %0d failed", nth);
      errors = errors + 1;
    end
  endtask

  initial begin
    errors = 0;
    d = 0; v = 4'b10xz; w = {50{2'b10}};
    #5;
    check(a === 1'bz, 1);
    check(b === 1'b0, 2);
    check(c === 1'b0, 3);
    check(e === 1'bz, 4);
    check(f === 1'bz, 5);
    check(g === 1'bz, 6);
    check(h === 1'b0, 7);
    check(va === 4'b1zxz, 8);
    check(vb === 4'bz0xz, 9);
    check(vc[3] === 1'bx && vc[2] === 1'bz, 10);
    check(wa === {50{2'b1z}}, 11);
    check(wb === {50{2'bz0}}, 12);
    check(na === 4'b1zxz, 13);
    d = 1; v = 4'b0110; w = {50{2'b01}};
    #5;
    check(a === 1'b1, 14);
    check(b === 1'bz, 15);
    check(c === 1'b1, 16);
    check(e === 1'b1, 17);
    check(f === 1'b0, 18);
    check(g === 1'b1, 19);
    check(h === 1'b1, 20);
    check(va === 4'bz11z, 21);
    check(vb === 4'b0zz0, 22);
    check(wa === {50{2'bz1}}, 23);
    check(wb === {50{2'b0z}}, 24);
    check(na === 4'bz11z, 25);
    if (errors == 0) $display("PASSED");
  end
endmodule
