// Module which contains itself
module leaf (input logic a);
  leaf u (.a(a));
endmodule

module recurse9;
  leaf u (.a(1'b0));
endmodule
