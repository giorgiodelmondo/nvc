module bad;
  initial #1 $fatal(1, "wanted");
endmodule
module good;
  initial #1 $finish(2);
endmodule
module last;
  initial #1 $finish;
  final $fatal(1, "at the end");
endmodule
