module ia_inv (input a, output y);
  assign y = ~a;
endmodule

module ia_reg #(parameter W = 2, parameter ID = 0) (input clk, input [W-1:0] d, output reg [W-1:0] q);
  integer n = 0;
  always @(posedge clk) begin q <= d; n = n + 1; end
endmodule

module ia_bidir (inout p, input en, input v);
  assign p = en ? v : 1'bz;
endmodule

primitive ia_and (o, a, b);
  output o; input a, b;
  table 1 1 : 1; 0 ? : 0; ? 0 : 0; endtable
endprimitive

module ia_low (input a, output y);
  assign y = a;
endmodule

module ia_add #(parameter P = 1) (input [1:0] a, output [1:0] y);
  assign y = a + P;
  reg [3:0] loc = 0;
endmodule

module ia_mid (input [3:0] a, output [3:0] y);
  ia_add l [1:0] (.a, .y(y));
endmodule

module instarr1;
  localparam N = 4;
  logic [3:0] a, y, y2;
  logic [0:3] r, ry;
  logic clk = 0;
  logic [7:0] d, q;
  logic [3:0] qh, ql;
  wire  [2:0] bus;
  logic [2:0] en, v;
  wire  [1:0] uo;
  logic [1:0][3:0] pk; wire [1:0][3:0] pkq;
  logic [7:4] off; wire [7:4] offy;
  logic [1:0] mem [2]; wire [1:0] memq [2];
  wire [3:0] ye, yc, ys;
  wire [7:0] z;
  logic [0:7] dr = 8'b11100100;
  wire [0:7] zr;
  wire [3:0] w, x, pp;
  wire [7:0] mo;
  wire [5:0] sw;
  logic [2:0][1:0] sv = 6'b01_10_11;
  integer errors = 0;

  // Indexed part selects as connections
  for (genvar i = 0; i < 2; i++) begin : gb
    ia_low lp [3:0] (d[i*4 +: 4], z[i*4 +: 4]);
    ia_low lq [3:0] (dr[i*4 +: 4], zr[i*4 +: 4]);
  end
  ia_low lr [3:0] (d[7 -: 4], w[3 -: 4]);
  ia_low ls [1:0] (dr[5 -: 2], x[3 -: 2]);
  ia_low lt [1:0] (dr[6:7], x[1:0]);

  // Arrays inside arrays and defparam with one element
  ia_mid m [1:0] (.a(8'b00011011), .y(mo));
  defparam d2[1].P = 2;
  ia_add d2 [1:0] (4'b1011, pp);
  ia_add #(0) d3 [2:0] ({sv[0], sv[2:1]}, sw);

  ia_inv u [3:0] (.a(a), .y(y));
  ia_inv u2 [N] (a, y2);
  ia_inv u3 [0:3] (.a(r), .y(ry));
  ia_reg #(.W(2)) ff [3:0] (.clk, .d(d), .q(q));
  ia_reg #(2) fg [4:1] (clk, d, {qh, ql});
  ia_bidir bd [2:0] (.p(bus), .en(en), .v(v));
  ia_and g [1:0] (uo, a[1:0], a[3:2]);
  ia_reg #(4) fp [1:0] (clk, pk, pkq);
  ia_inv uo2 [3:0] (off, offy);
  ia_reg #(2) fm [2] (clk, mem, memq);
  ia_inv ue [3:0] (a + 4'd1, ye);
  ia_inv uc [3:0] (1'b1, yc);
  ia_inv us [3:0] (d[5:2], ys);
  ia_inv un [3:0] (.a(a), .y());

  initial begin
    a = 4'b0011; r = 4'b0001; d = 8'b11_10_01_00; en = 3'b101; v = 3'b001;
    pk = 8'ha5; off = 4'b1000; mem[0] = 1; mem[1] = 2;
    m[1].l[0].loc = 5;
    #1 clk = 1; #1;
    if (y !== 4'b1100 || y2 !== 4'b1100 || ry !== 4'b1110) errors++;
    if (q !== d || qh !== 4'b1110 || ql !== 4'b0100) errors++;
    if (bus !== 3'b0z1 || uo !== 2'b00) errors++;
    if (pkq !== pk || offy !== 4'b0111) errors++;
    if (memq[0] !== 1 || memq[1] !== 2) errors++;
    if (ye !== 4'b1011 || yc !== 4'b0000 || ys !== 4'b0110) errors++;
    if (u[0].a !== 1 || u[3].a !== 0 || u3[3].a !== 1) errors++;
    if (ff[3].q !== 2'b11 || ff[1].q !== 2'b01) errors++;
    if (fg[4].n !== 1) errors++;
    if (z !== d || zr !== 8'b11100100) errors++;
    if (w !== 4'b1110 || x !== 4'b0100) errors++;
    if (mo !== 8'b01101100 || m[1].l[0].loc !== 5) errors++;
    if (pp !== 4'b0000 || sw !== 6'b110110) errors++;
    if (errors == 0) $display("PASSED");
    else $display("FAILED %0d", errors);
  end
endmodule
