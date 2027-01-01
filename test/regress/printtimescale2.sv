// The precision of a module inside another one is its own
module printtimescale2;
  timeunit 1ns;
  timeprecision 10ps;

  module inner;
    timeunit 1us;
    timeprecision 100ns;
    initial #2 $printtimescale;
    initial #1.26 $display("inner %0d", $time);
  endmodule

  inner i();
  initial #1 $printtimescale;
endmodule
