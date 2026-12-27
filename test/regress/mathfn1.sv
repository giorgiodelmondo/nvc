// Trigonometric and hyperbolic functions
module mathfn1; int bad = 0; task c(int n, real a, real b); if (a - b > 1e-9 || b - a > 1e-9) $fatal(1, "check %0d: %f %f", n, a, b); endtask
 initial begin c(1, $asin(1.0), 1.5707963267949); c(2, $acos(0.0), 1.5707963267949); c(3, $atan(1.0), 0.785398163397448); c(4, $atan2(1.0, -1.0), 2.35619449019234); c(5, $hypot(3.0, 4.0), 5.0);
 c(6, $sinh(1.0), 1.1752011936438); c(7, $cosh(1.0), 1.54308063481524); c(8, $tanh(1.0), 0.761594155955765); c(9, $asinh(1.0), 0.881373587019543); c(10, $acosh(2.0), 1.31695789692482); c(11, $atanh(0.5), 0.549306144334055); c(12, $atan2(1, 2), 0.463647609000806);
 $display("PASSED"); end endmodule
