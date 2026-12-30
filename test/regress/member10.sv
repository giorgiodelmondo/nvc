// A member of a structure parameter in the index of a driven variable
package member10_pkg;
   typedef struct packed { int unsigned N; int unsigned W; } cfg_t;
endpackage

module sub #(parameter member10_pkg::cfg_t C = '0)
            (input logic [C.N-1:0][31:0] i, output logic [C.N*2-1:0][31:0] o);
   logic [C.N*2-1:0][1:0] e;
   for (genvar k = 0; k < C.N; k++) begin : g
      assign o[k] = i[k];
      assign o[k+C.N] = ~i[k];
      assign e[k] = 2'b00;
      assign e[k+C.N] = 2'b01;
   end
   initial #1 if (e !== 8'b01010000) $fatal(1, "e %b", e);
endmodule

module member10;
   localparam member10_pkg::cfg_t C = '{N: 2, W: 8};
   logic [3:0][31:0] o;
   sub #(C) u ({32'd1, 32'd2}, o);
   initial begin
      #2;
      if (o !== 128'hfffffffefffffffd0000000100000002) $fatal(1, "o %h", o);
      $display("PASSED");
   end
endmodule
