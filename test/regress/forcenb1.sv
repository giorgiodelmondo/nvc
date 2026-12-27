// Force of a variable that has a pending non-blocking assignment
module forcenb1;
  logic [3:0] f = 0, g = 0;

  initial begin
    f <= #6 9;
    #5 force f = 2;
    #0 $display("f=%h", f);
    #2 $display("f=%h", f);
    release f;
    #1 $display("f=%h", f);
    f = 4;
    #1 $display("f=%h", f);
  end

  initial begin
    #20 force g = 2;
    g <= 9;
    #1 $display("g=%h", g);
    g = 3;
    #1 $display("g=%h", g);
    release g;
    #1 $display("g=%h", g);
    g <= 4;
    #1 $display("g=%h", g);
  end
endmodule
