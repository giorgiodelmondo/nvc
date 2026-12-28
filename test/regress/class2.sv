module class2;
  class point;
    int x;
  endclass

  point p;

  initial begin
    p = new;
    #1 p.x = 1;
    p = null;
    #1 $display("%0d", p.x);    // Error
    $display("not reached");
  end
endmodule
