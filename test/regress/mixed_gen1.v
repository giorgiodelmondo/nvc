// Parameters with a type, set by generics of a VHDL component
`begin_keywords "1800-2012"
module genmod #(parameter bit FLAG = 0, parameter real GAIN = 1.0,
                parameter logic BITV = 1'b0,
                parameter logic [7:0] VEC = 8'h00, parameter W = 4'd3,
                parameter int N = 0)
   (output logic [31:0] o_flag, o_gain, o_bit, o_vec, o_bits, o_n);
   if (FLAG)
      assign o_flag = 1;
   else
      assign o_flag = 0;
   assign o_gain = int'(GAIN * 100.0);
   assign o_bit  = {31'b0, BITV};
   assign o_vec  = {24'b0, VEC};
   assign o_bits = $bits(W) * 256 + W;
   assign o_n    = N;
endmodule
