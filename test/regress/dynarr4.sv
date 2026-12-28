module dynarr4;
  int d[];
  int n = -1;

  initial begin
    #1;
    d = new[n];                 // Error
    $display("not reached");
  end
endmodule
