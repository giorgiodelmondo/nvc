module inside2;
  int a, m [0:3];
  real r;
  initial begin
    if (a inside {m}) ;
    if (r inside {1, 2}) ;
    if (a ==? r) ;
    casez (a) inside 1: ; endcase
    case (a) inside [r:2]: ; endcase
  end
endmodule
