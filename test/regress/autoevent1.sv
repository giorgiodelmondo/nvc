// Event controls on automatic variables changed by another process
module autoevent1;
  task automatic t(input int n); reg [5:1] pos; real r; string s; int k;
    pos = 0; k = 0;
    fork
      begin #5 pos[1] = 1; #5 pos[1] = 0; #5 r = 1.5; #5 s = "a"; #5 k = 1; #5 k = 1; #5 k = 2; end
      begin @(posedge pos[1]) $display("%0d pos %0t (%0d)", n, $time, 5); @(negedge pos[1]) $display("%0d neg %0t (10)", n, $time);
        @(r) $display("%0d r %0t (15)", n, $time); @(s) $display("%0d s %0t (20)", n, $time); @(k) $display("%0d k %0t (25)", n, $time); @k $display("%0d k %0t (35)", n, $time); end
    join
  endtask
  initial t(1);
  initial begin #100 t(2); end
endmodule
