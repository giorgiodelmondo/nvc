// The two sides of a port that is an array are separate objects
module sel (input logic [1:0] s [1], input logic [1:0] l,
            input logic [3:0] valid, output logic [1:0] tag,
            output logic [1:0] vic [1]);
  always_comb begin
    tag = s[0];
    vic[0] = l;
    for (int i = 3; i >= 0; i--)
      if (!valid[i]) vic[0] = 2'(i);
  end
endmodule

module sum (input logic [7:0] m [8], output logic [7:0] s);
  always_comb begin
    s = 0;
    foreach (m[i]) s += m[i];
  end
endmodule

module two (input logic [7:0] r [2], output wire logic [7:0] y [2]);
  assign y[0] = r[1];
  assign y[1] = r[0];
endmodule

module vport4;
  logic [1:0] m, l, tag, s [1], vic [1];
  logic [3:0] valid;
  logic chk;
  logic [7:0] mem [8], total;
  logic [7:0] big [4];
  wire [7:0] y [2];

  always_comb begin
    s[0] = m;
    if (chk) s[0] = vic[0];
  end

  sel u1 (.s, .l, .valid, .tag, .vic);
  sum u2 (mem, total);
  two u3 (big[1:2], y);

  initial begin
    m = 0; chk = 0; l = 3; valid = 4'b1111;
    foreach (mem[i]) mem[i] = 8'(i);
    foreach (big[i]) big[i] = 8'(i + 16);
    #1 $display("%0d %0d %0d %h %h", vic[0], tag, total, y[0], y[1]);
    chk = 1; valid = 4'b1011; mem[3] = 100; big[2] = 8'hff;
    #1 $display("%0d %0d %0d %h %h", vic[0], tag, total, y[0], y[1]);
    $finish;
  end
endmodule
