// Module paths in both directions between two inout ports
module pathswitch(inout a, inout b, input dir);
  specify
    (a => b) = 3;
    (b => a) = 5;
  endspecify
  assign b = dir ? a : 1'bz;
  assign a = dir ? 1'bz : b;
endmodule

module pathinout1;
  wire a, b;
  reg dir = 1, v = 0;
  reg [3:0] got;
  assign a = dir ? v : 1'bz;
  assign b = dir ? 1'bz : v;
  pathswitch u(a, b, dir);
  initial begin
    #20 v = 1;
    #2 got[0] = b;
    #2 got[1] = b;
    #20 dir = 0;
    #20 v = 0;
    #4 got[2] = a;
    #2 got[3] = a;
    if (got === 4'b0110)
      $display("PASSED");
    else
      $display("FAILED %b", got);
  end
endmodule
