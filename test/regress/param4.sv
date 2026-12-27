module m #(parameter int D [4] = '{1,2,3,4}, parameter int S = 1) (); initial $display("%0d %0d", D[0], S); endmodule
module param4; m #(.D('{1,2,3})) a(); endmodule
