// Size of an array parameter given by another parameter
module rom #(parameter int N = 4, parameter logic [7:0] D [N] = '{8'd1, 8'd2, 8'd3, 8'd4})
            (input logic [1:0] a, output logic [7:0] q);
  assign q = D[a];
endmodule
module tab #(parameter int W = 2, parameter int T [0:2**W-1][W] = '{default: '{default: 7}}, localparam int L = $size(T))
            (output int o, output int l);
  assign o = T[L-1][W-1];
  assign l = L;
endmodule
module arrpar4;
  wire [7:0] q, r, s;
  int o1, l1, o2, l2;
  rom u (.a(2'd2), .q(q));
  rom #(.N(2), .D('{8'd5, 8'd6})) v (.a(2'd1), .q(r));
  rom #(3, '{8'd7, 8'd8, 8'd9}) w (.a(2'd2), .q(s));
  tab t1 (o1, l1);
  tab #(1, '{'{1}, '{5}}) t2 (o2, l2);
  initial begin
    #1;
    if (q !== 8'd3 || r !== 8'd6 || s !== 8'd9) $fatal(1, "%0d %0d %0d", q, r, s);
    if (o1 != 7 || l1 != 4 || o2 != 5 || l2 != 2) $fatal(1, "%0d %0d %0d %0d", o1, l1, o2, l2);
    $display("PASSED");
  end
endmodule
