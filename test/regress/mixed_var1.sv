// Variables driven by continuous assignments and ports
module varinv (input logic i, output wire o);
  assign o = ~i;
endmodule

module varmod (input logic s, output logic y, output logic z,
               output logic [3:0] w, output logic n);
  logic t;

  assign y = s;
  assign w[3:2] = {s, ~s};
  assign w[1:0] = {s, ~s};
  assign t = s;

  // Output ports drive variables
  varinv u1 (.i(s), .o(z));
  varinv u2 (.i(t), .o(n));
endmodule
