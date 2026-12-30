// Forks with a name disabled by the process that started them or by another
module disable4; int n = 0, m = 0, k = 0, a = 0, b = 0, c = 0, d = 0, e = 0, errors = 0;
task chk(int i, logic ok); if (ok !== 1) begin errors++; $display("FAILED %0d", i); end endtask
initial begin fork : gg #5 n = 1; join_none #1 disable gg; #10 chk(1, n == 0); end
initial begin fork : hh #5 m = 1; #6 m = 2; join_none #20; end
initial #2 disable hh;
initial #15 chk(2, m == 0);
// Time limit, the usual form
initial begin fork : t1 begin #3 a = 1; end begin #7 a = 2; end join_any disable t1; chk(3, $time == 3 && a == 1); #10 chk(4, a == 1); end
initial begin fork : t2 begin #30 b = 1; end begin #7 b = 2; end join_any disable t2; chk(5, $time == 7 && b == 2); #40 chk(6, b == 2); end
// The process which waits for the join continues
initial begin fork : t3 #50 c = 1; #60 c = 2; join chk(7, $time == 4 && c == 0); #100 chk(8, c == 0); end
initial #4 disable t3;
// Block inside another one
initial begin : o1 begin : i1 #5 d = 1; #5 d = 2; end chk(9, $time == 6 && d == 1); #1 d = d + 10; end
initial #6 disable o1.i1;
initial begin fork : f4 begin : w1 #8 e = e + 1; end begin : w2 #9 e = e + 10; end join chk(10, e == 10); end
initial #2 disable f4.w1;
// Again in a loop, with nested processes
int g = 0;
initial repeat (3) begin fork : f5 begin fork #4 g = g + 100; #1 g = g + 1; join end #2; join_any disable f5; #10; end
initial #60 chk(11, g == 3);
initial #200 if (errors == 0) $display("PASSED");
endmodule
