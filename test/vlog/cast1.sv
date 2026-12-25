module cast1;
  typedef logic mem_t [3:0];
  int i;
  initial begin
    i = const'(i);         // Error
    i = string'(i);        // Error
    i = mem_t'(i);         // Error
  end
endmodule
