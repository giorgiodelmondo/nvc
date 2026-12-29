// Recursion, disable, casez, repeat and delays in assignments
module vproc1; integer n,k; event e; reg [3:0] r; reg clk; time t;
task automatic fact(input integer x, output integer y); integer z; if (x<2)
   y=1; else begin fact(x-1,z); y=x*z; end endtask
function automatic integer fib(input integer x); fib =
   x<2?x:fib(x-1)+fib(x-2); endfunction
initial begin fact(5,n); if (n!=120) $display("FAILED 1"); if (fib(10)!=55)
   $display("FAILED 2");
 n=0; repeat(3) n=n+1; repeat(-2) n=n+1; repeat(1'bx) n=n+1; if(n!=3)
    $display("FAILED 3 %0d",n);
 begin:o for(k=0;k<10;k=k+1) begin:l if (k==3) disable l; if (k==6) disable
    o; n=n+1; end end if (n!=8||k!=6) $display("FAILED 4 %0d",n);
 fork #3 n=1; #5 n=2; begin #1 disable tm; end join if ($time!=5||n!=2)
    $display("FAILED 5");
 r=4'b0; casez(4'b1x0z) 4'b0???:r=1; 4'b1x0?:r=2; default:r=3; endcase if
    (r!==2) $display("FAILED 6 %0d",r); casex(4'b1x0z) 4'b110z:r=4;
    default:r=5; endcase if (r!==4) $display("FAILED 7"); case(1'b1)
    r[0]:n=1; r[2]:n=9; endcase if (n!=9) $display("FAILED 8");
 clk=0; fork begin @(posedge clk); t=$time; end #4 clk=1; join if (t!=9)
    $display("FAILED 9 %0d",t); r=1; r=#2 r+1; if ($time!=11||r!=2)
    $display("FAILED 10"); r<=repeat(2) @(posedge clk) 7; #1 clk=0; #1 clk=1;
    #1 if(r!=2) $display("FAILED 11"); clk=0; #1 clk=1; #1 if (r!=7)
    $display("FAILED 12 %0d",r);
 $display("PASSED"); $finish; end
initial begin:tm #20 $display("FAILED disabled"); end endmodule
