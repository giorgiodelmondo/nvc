// Time scale of other modules, packages and after `resetall
timeunit 100ps / 10ps;

task unit_task;
  $printtimescale;
endtask

package printtimescale3_pack;
  timeunit 10us / 100ns;
  task pack_task;
    $printtimescale;
  endtask
  class c;
    task run;
      $printtimescale();
    endtask
  endclass
endpackage

`timescale 100us/1ns
module quiet;
  wire w;
endmodule

module own;
  timeunit 1s;
  timeprecision 10ms;
  reg r;
endmodule

module part;
  timeprecision 1ps;
endmodule

`resetall
module none;
  reg r;
endmodule

`timescale 10ns/100ps
module printtimescale3;
  import printtimescale3_pack::*;
  quiet u1 ();
  own u2 ();
  part u3 ();
  none u4 ();
  c obj;
  initial begin
    $printtimescale;
    $printtimescale(u1);
    $printtimescale(u2);
    $printtimescale(u3);
    $printtimescale(u4);
    unit_task;
    pack_task;
    obj = new;
    obj.run;
    $display("%0t", 1.26);
  end
endmodule
