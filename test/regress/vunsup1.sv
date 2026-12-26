module vunsup1a;
  typedef union { int a; int b; } unpacked_t;
  unpacked_t s;

  initial begin
    s.a = 4;
    $display("%0d", s.a);
  end
endmodule

module vunsup1b;
  int d[];

  initial begin
    d = new[4];
    d[2] = 9;
    $display("%0d", d[2]);
  end
endmodule
