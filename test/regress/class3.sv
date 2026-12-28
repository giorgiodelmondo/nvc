module class3;
  class point;
    int x;
  endclass

  task automatic set(point p);
    p.x = 1;                    // Error
  endtask

  initial begin
    set(null);
    $display("not reached");
  end
endmodule
