module nested2;
  int x;
  module good #(parameter int P = 1) (output int o);
    module inner;
      initial x = P;
    endmodule
    assign o = x + P;
  endmodule
  module typed #(parameter type T = int);   // Error
    T v;
  endmodule
  module good;                              // Error
  endmodule
  module late;
    initial y = 1;                          // Warning
  endmodule
  int y, z;
  interface bus;
    logic w;
  endinterface
  bus b();
  good g(z);
endmodule
