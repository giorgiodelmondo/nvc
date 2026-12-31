// Wrong members in hierarchical names
module leaf;
  struct { logic [7:0] data; struct { bit q; } one[2]; } r;
endmodule

module hiername2;
  leaf u();
  wire [7:0] w = hiername2.u.r.date;
  wire v = hiername2.u.r.one[1].p;
endmodule
