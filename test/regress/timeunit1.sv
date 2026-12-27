`timescale 1ns/1ns
module timeunit1_m1; timeunit 1ns; timeprecision 10ps; initial begin #1.234 $display("m1 %f", $realtime); #0.5ns $display("m1 %f", $realtime); #1500ps $display("m1 %f %t", $realtime, $realtime); end endmodule
module timeunit1_m2; timeunit 1us / 1ns; localparam time P = 5us; realtime q = 2.5us; initial begin #P $display("m2 %f %0t %f", $realtime, $time, q); #1.2345678 $display("m2 %f", $realtime); end endmodule
module timeunit1_m3; initial begin #1.5 $display("m3 %f", $realtime); #1.4ns $display("m3 %f", $realtime); #1500ps $display("m3 %f", $realtime); #(0.5 + 1ns) $display("m3 %f", $realtime); end endmodule
package timeunit1_pk; timeunit 1ps; timeprecision 1ps; localparam realtime D = 2ns; endpackage
module timeunit1_m4; timeprecision 1ps; timeunit 1ps; import timeunit1_pk::*; int k = 2.6ps; logic [15:0] v = 3ns; initial begin $display("m4 %f %0d %0d %f %f", D, k, v, 1.5ns, 0.0004ns); #(10ns / 3) $display("m4 %f", $realtime); #(D) $display("m4 %f", $realtime); end endmodule
interface timeunit1_ifc; timeunit 100ps; timeprecision 10ps; initial #1 $display("ifc %f", $realtime); endinterface
module timeunit1; timeunit1_m1 a(); timeunit1_m2 b(); timeunit1_m3 c(); timeunit1_m4 d(); timeunit1_ifc i(); parameter P = 2.5ns; parameter int Q = 7ns; initial $display("%f %0d %f", P, Q, 1s); endmodule
