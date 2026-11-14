module live1_v(input i, output o);
  wire w;
  assign w = !i;
  assign o = w;
endmodule
