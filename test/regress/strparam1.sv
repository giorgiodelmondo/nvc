// String parameters without a type
module sub #(parameter F = "", parameter string G = "") ();
  localparam string S = F;
  localparam string T = (F != "") ? F : "none";
  localparam string U = G == "" ? "x" : G;
  initial $display("[%s] [%s] [%s]", S, T, U);
endmodule
module strparam1; sub a(); sub #("file", "gg") b(); endmodule
`define LAST_LINE_WITHOUT_NEWLINE 1