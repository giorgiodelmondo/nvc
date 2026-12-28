// Modules and primitives have a separate name space, IEEE 1800-2023
// section 3.13
module led (a, y);
  parameter N = 1;
  input a;
  output [N-1:0] y;
  assign y = {N{a}};
endmodule

module inv (input a, output y);
  assign y = ~a;
endmodule

primitive nudp (y, a);
  output y;
  input a;
  table
    0 : 1;
    1 : 0;
  endtable
endprimitive

module board (input a, output [3:0] led, output inv, output [1:0] v);
  wire nudp;
  led #(.N(4)) u_led (.a(a), .y(led));
  inv u_inv (.a(a), .y(inv));
  inv u_arr [1:0] (.a(a), .y(v));
  nudp (nudp, inv);
  generate
    if (1) begin : g
      wire board;
      inv inv (.a(nudp), .y(board));
      inv other (.a(board), .y());
    end
  endgenerate
endmodule

module modname1;
  reg a = 1;
  wire [3:0] l;
  wire [1:0] v;
  wire n;
  board b (a, l, n, v);

  initial begin
    #1;
    if (l === 4'hf && n === 1'b0 && v === 2'b00 && b.nudp === 1'b1
        && b.g.board === 1'b0)
      $display("PASSED");
    else
      $display("FAILED %b %b %b %b %b", l, n, v, b.nudp, b.g.board);
  end
endmodule
