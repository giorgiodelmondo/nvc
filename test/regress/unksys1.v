// Clear message for an unknown system task when it is called
module unksys1; integer r; initial begin $display("a"); if (0) $foo_bar(1); if (0) r = $foo_func(2); #1 $foo_bar(1); $display("b"); end endmodule
