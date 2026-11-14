module vstop2;
  integer count = 0;

  initial begin
    #10 count = 1;
    $stop;
    count = 2;
    #10 count = 3;
  end
endmodule
