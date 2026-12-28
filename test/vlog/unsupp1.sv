extern module foo (input a);

config cfg;
  design work.unsupp1;
  default liblist work;
endconfig : cfg

module unsupp1;
  wire o;
  reg  d, g;
  nmos n1 (o, d, g);
  rcmos #1 (o, d, g, ~g);
  initial begin
    #1step;
    d = 1;
  end
endmodule

interface iface;
  extern task t();
endinterface
