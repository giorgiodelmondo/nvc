// Edges in the table of a primitive when several events happen at the
// same time
primitive ff_udp (q, d, c);
  output q; reg q; input d, c;
  table // d  c  : q : q+
         0 (01) : ? : 0;
         1 (01) : ? : 1;
         ? (10) : ? : -;
         ? (x0) : ? : -;
         * ?    : ? : -;
  endtable
endprimitive

primitive ffi_udp (q, d, c, r);
  output q; input d, c, r;
  reg q;
  initial q = 1'b1;
  table // d  c  r : q : q+
         ?  ?  1 : ? : 0;
         ?  ? (10) : ? : -;
         0  r  0 : ? : 0;
         1  r  0 : ? : 1;
         ?  f  0 : ? : -;
         ?  n  0 : ? : -;
         *  ?  0 : ? : -;
  endtable
endprimitive

module udp4;
  reg c = 0, d = 0, r = 0, dr = 1;
  wire q0, q1, q2, p0, p1, p2, t, i0, i1, i2;
  wire dt = dr ? 1'b0 : ~t;
  reg [7:0] seen;
  integer i, errors = 0, changes = 0;

  ff_udp u0 (q0, d, c);
  ff_udp u1 (q1, q0, c);
  ff_udp u2 (q2, q1, c);

  ff_udp w2 (p2, p1, c);                 // In the opposite order
  ff_udp w1 (p1, p0, c);
  ff_udp w0 (p0, d, c);

  ff_udp ut (t, dt, c);                  // Divides by two

  ffi_udp v0 (i0, ~i2, c, r);            // Counter with a twisted ring
  ffi_udp v1 (i1, i0, c, r);
  ffi_udp v2 (i2, i1, c, r);

  always @(t) changes = changes + 1;

  task check(input [2:0] want);
    if ({q0, q1, q2} !== want || {p0, p1, p2} !== want) begin
      $display("FAILED at %0t: %b%b%b %b%b%b, expected %b", $time, q0, q1, q2,
               p0, p1, p2, want);
      errors = errors + 1;
    end
  endtask

  task ring(input [2:0] want);
    if ({i0, i1, i2} !== want) begin
      $display("FAILED at %0t: %b%b%b, expected %b", $time, i0, i1, i2, want);
      errors = errors + 1;
    end
  endtask

  initial begin
    #1 ring(3'b111);
    r = 1;
    #1 ring(3'b000);
    r = 0;
    #3;
    repeat (3) begin c = 1; #5 c = 0; #5; end
    check(3'b000);
    ring(3'b111);
    d = 1; dr = 0;
    #1 changes = 0;
    #4 c = 1; #1 check(3'b100); ring(3'b011); seen[0] = t;
    #4 c = 0;
    d = 0;
    #5 c = 1; #1 check(3'b010); ring(3'b001); seen[1] = t;
    #4 c = 0;
    #5 c = 1; #1 check(3'b001); ring(3'b000); seen[2] = t;
    #4 c = 0;
    #5 c = 1; #1 check(3'b000); ring(3'b100); seen[3] = t;
    if (seen[3:0] !== 4'b0101 || changes !== 4) begin
      $display("FAILED: %b, %0d changes", seen[3:0], changes);
      errors = errors + 1;
    end
    if (errors == 0) $display("PASSED");
  end
endmodule
