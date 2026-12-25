// Order of $strobe and $monitor against $display and their arguments
`timescale 1ns/1ns
module sub(input [3:0] d);
  integer n = 0;
  initial $monitor("%0t %m d=%h", $time, d);
  always @(d) $strobe("strobe %m %0t d=%b", $time, d);
endmodule
module strobe1;
  reg [3:0] a, b;
  reg [99:0] w;
  integer i, fd;
  real r = 1.0;
  reg [8*40-1:0] line;
  task tt(input [7:0] x, input [99:0] y); begin
     $strobe("task x=%0d a=%0d y=%h", x, a, y);
     #0 ;
  end endtask
  sub u(a);
  initial begin
    fd = $fopen("strobe1.out", "w");
    a = 1; b = 2; w = 100'h123456789abcdef0123456789;
    $strobe("s1 a=%0d b=%0d", a, b);
    $display("d1 a=%0d", a);
    b <= 7;
    a = 3;
    $write("w1\n");
    for (i = 0; i < 3; i = i + 1) $strobe("loop i=%0d", i);
    begin : blk reg [7:0] l; l = 5; $strobe("l=%0d a+l=%0d", l, a + l); l = 6; end
    tt(8, w); tt(9, w+1);
    #5 a = 4; #0 a = 5; $strobeb(a); $strobeh(a,,b); $strobeo(a);
    $fstrobe(fd, "fs a=%0d", a); $fmonitor(fd, "fm a=%0d b=%0d", a, b);
    #5 a = 5;
    #5 $monitor("%0t top a=%0d b=%0d", $time, a, b);
    #5 a = 6; a = 5;
    #5 a = 6;
    #5 $monitoroff; a = 7;
    #5 $monitoron;
    #5 b = 0; $monitoroff;
    #5 a = 1; $monitoron; $strobe("last"); 
    #1 $fclose(fd);
    b = 3;
    #1 fd = $fopen("strobe1.out", "r");
    while ($fgets(line, fd) != 0) $write("file: %0s", line);
    $fclose(fd);
    $monitoroff;
    // Enough arguments to be passed in memory
    #1 $strobe("%0d %0d %0d %0d %0d %0d %0d %0d %0d %0d %0d %0d %0d %0d %0d %0d %0d %0d %0d %0d %0d %0d %h end",
               a, b, i, a+1, b+1, i+1, a+2, b+2, i+2, a+3, b+3, i+3, a+4, b+4, i+4, a+5, b+5, i+5, a+6, b+6, i+6, a+7, w);
    #1 $strobe("bad %q", a);
    #1 $monitoron;
    $monitor("%0t %t %0d re=%f", $stime, $realtime, a, r);
    #1 r = 2.5;
    #1 r = 2.5;
    #1 $finish;
  end
endmodule
