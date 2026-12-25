// The word none is only reserved in the `default_nettype directive
`default_nettype none
module sub(input wire none, output wire o);
  assign o = !none;
endmodule
`default_nettype wire
module nettype1;
  reg  none;
  wire w;
  sub u (.none(none), .o(w));
  initial begin
    none = 0;
    #1;
    if (w === 1'b1) $display("PASSED"); else $display("FAILED");
  end
endmodule
`default_nettype none
