// Assignments and ports which only copy a value
module sub(input [7:0] a, input s, output reg [7:0] q, output [3:0] n, inout [1:0] z);
  assign n = a[5:2];
  assign z = s ? 2'bzz : a[1:0];
  always @(a) q = a + 1;
endmodule
module copy1;
  reg [7:0] r = 8'h12, v = 0; reg [15:0] w = 16'habcd; reg s = 0;
  wire [7:0] y, y2, two, q, up; wire [3:0] n; wire [1:0] z; wire b, st, wk; wire [0:7] rev;
  wire [15:0] parts; wire [7:0] low8, big16; reg [7:0] m [0:3]; wire [7:0] word;
  wire [7:0] del;
  integer errors = 0, ny = 0;
  assign y = r;
  assign y2 = y;                    // net to net: the strength is replaced
  assign rev = r;
  assign b = r[4];
  assign parts[15:8] = r, parts[7:0] = w[11:4];
  assign low8 = w;                 // truncated
  assign two = r;                   // two drivers
  assign two = v;
  assign (weak1, weak0) wk = r[0];
  assign st = wk;
  pullup (wk);
  assign word = m[2];
  assign #2 del = r;
  sub u(.a(r), .s(s), .q(q), .n(n), .z(z));
  sub u2(.a(q), .s(1'b1), .q(up), .n(), .z());
  always @(y) ny = ny + 1;
  task check(input [255:0] what, input [15:0] got, input [15:0] want);
    if (got !== want) begin errors = errors + 1; $display("FAILED %0s %0t: %h not %h", what, $time, got, want); end
  endtask
  task all(input [7:0] x);
    begin
      check("y", y, x); check("y2", y2, x); check("rev", rev, x); check("b", b, x[4]);
      check("parts", parts, {x, w[11:4]}); check("low8", low8, w[7:0]);
      check("q", q, x + 8'd1); check("up", up, x + 8'd2); check("n", n, x[5:2]);
    end
  endtask
  initial begin
    m[2] = 8'h77;
    #1 all(8'h12); check("two", two, 8'b000x00x0); check("word", word, 8'h77);
    check("z", z, 2'b10); check("del x", del, 8'hxx);
    #1 r = 8'h5a; v = 8'h5a; m[2] = 8'h01;
    #0 #0 check("y now", y, 8'h5a); check("up now", up, 8'h5c);
    #1 all(8'h5a); check("two", two, 8'h5a); check("word", word, 1); check("del", del, 8'h12);
    $display("%v %v %v %v", y[1], wk, st, y2[0]);
    r = 8'bx1z0_1010; #1 check("y xz", y, 8'bx1z0_1010); check("y2 xz", y2, 8'bx1z0_1010);
    force y = 8'h33; #1 check("force", y, 8'h33); check("force2", y2, 8'h33);
    r = 8'h44; #1 check("forced", y, 8'h33); release y; #1 check("release", y, 8'h44); check("rel2", y2, 8'h44);
    s = 1; #1 check("z off", z, 2'bzz);
    ny = 0; r = 8'h45; r = 8'h46; #1 check("events", ny, 1);
    w = 16'h1234; #1 all(8'h46);
    if (errors == 0) $display("PASSED");
  end
endmodule
