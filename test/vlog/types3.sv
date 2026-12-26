module types3;
  logic [3:0] v, w [2];
  initial begin
    v[1][2] = 1;
    w[1][2][3] = 1;
  end
endmodule
