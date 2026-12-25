// Tasks which write formatted text to a variable
`timescale 1ns/1ps
module sformat1;
  reg [8*20-1:0] s, f; reg [8*4-1:0] t4; reg [8*3-1:0] arr[0:1]; reg [199:0] big;
  integer n; real r = 1.5;
  task tk(input integer x); reg [79:0] l; begin $sformat(l, "l%0d", x); $display("%0s", l); end endtask
  initial begin
    $sformat(s, "%0d-%h-%s", 42, 8'hf0, "ab"); $display("<%s> <%0s>", s, s);
    f = "v=%0d,%b"; $sformat(s, f, 7, 2'b1x); $display("<%0s>", s);
    $swrite(s, "a", 5, " %0d", 6); $display("<%0s>", s);
    $swriteh(s, 8'h1f, "z"); $display("<%0s>", s);
    $swriteb(t4, 3'b101); $display("<%s>", t4);
    $sformat(t4, "%s", "abcdefgh"); $display("<%s>", t4);
    $sformat(arr[1], "x%0dy", 3); $display("<%s>", arr[1]);
    tk(77);
    #1.5 $sformat(s, "%t|%m|%f", $realtime, r); $display("<%0s>", s);
    $display("%s|%0s|", $sformatf("q%0d", 3), $sformatf("%0t", $realtime));
    $display($sformatf("in %%d %0d", 4), " more ", $sformatf("%s", "x"));
    s = $sformatf("%0d+%0d", 1, 2); $display("%0s", s);
    big = {$sformatf("A%0d", 1)}; $display("%0s", big);
    if ($sformatf("%0d", 12) == "12") $display("eq");
    $info($sformatf("info %0d", 9)); $warning("err %s", $sformatf("e%0d", 8));
    $sformat(s, "%0d", 1, 2);
  end
endmodule
