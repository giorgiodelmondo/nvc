// A forced signal follows the expression until it is released
module sub(input logic [3:0] i, output logic [3:0] o); logic [3:0] r; always_comb r = i + 1; assign o = r; endmodule
module force7;
  logic [3:0] a, b, q, r, s, m [2]; wire [3:0] w, o1, o2; real x, y; logic [7:0] v; int bad = 0, n = 0;
  struct packed {logic [3:0] h, l;} st; string str; wire k; logic kk = 0; assign k = kk;
  assign w = 4'd9;
  sub u1(a, o1); sub u2(b, o2);
  function automatic logic [3:0] f(input logic [3:0] z); return z + b; endfunction
  task chk(int id, logic ok); if (!ok) $fatal(1, "check %0d", id); endtask
  task ft(input logic [3:0] val); force s = val; endtask
  task fm; force s = a; endtask
  if (1) begin : g logic [3:0] z, l = 3; initial begin #2 force z = a + l; #10 release z; end end
  initial begin
    a = 1; b = 2; x = 1.5; q = 0; m[0] = 0; v = 0; st = 0;
    force q = a + 4'd1; force w = a; assign r = a; force y = x * 2.0; force v[3:0] = a; force v[7:4] = b; force m[1] = a; force st.l = b;
    force u1.r = b; force {kk, st.h} = {a[0], a};
    #1 chk(1, q === 2 && w === 1 && r === 1 && y == 3.0 && v === 8'h21 && m[1] === 1 && st === 8'h12 && o1 === 2 && k === 1);
    a = 5; b = 6; x = 2.0; #1;
    chk(2, q === 6); chk(3, w === 5); chk(4, r === 5); chk(5, y == 4.0); chk(6, v === 8'h65); chk(7, m[1] === 5); chk(8, st === 8'h56); chk(9, o1 === 6 && o2 === 7);
    release q; release w; deassign r; release v[3:0]; release u1.r;
    a = 7; b = 3; #1;
    chk(10, q === 6); chk(11, w === 9); chk(12, r === 5); chk(13, v === 8'h35); chk(14, o1 === 8); chk(15, g.z === 10);
    q = 1; r = 2; chk(16, q === 1 && r === 2);
    force q = b; #1 chk(17, q === 3); force q = 4'd12; b = 4; #1 chk(18, q === 12);
    force q[1:0] = b[1:0]; b = 1; #1 chk(19, q === 4'b1101); force q = f(a); #1 chk(20, q === 8); b = 2; #1 chk(21, q === 8);
    ft(a); a = 8; #1 chk(22, s === 7); fm; #1 chk(23, s === 8); a = 9; #1 chk(24, s === 9); release s; a = 1; #1 chk(25, s === 9);
    force q = q + 1; #1 n = q; #1;
    repeat (2) begin force q = a; a = a + 1; #1 chk(26, q === a); release q; end
    #5 a = 0; #1 chk(27, g.z === 4);
    $display("PASSED"); $finish;
  end
endmodule
