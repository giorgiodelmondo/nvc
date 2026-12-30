// The skew check and the ones which are ignored
`timescale 1ns/1ns
module cell1(input c, d, output reg q);
  reg nt = 0;
  specify
    $skew(posedge c, posedge d, 5, nt);
    $skew(posedge c, negedge d, 8);
    $timeskew(posedge c, posedge d, 5, , 1, 0);
    $fullskew(posedge c, posedge d, 5, 6);
    $nochange(posedge c, d, 0, 0);
  endspecify
  always @(nt) q = nt;
endmodule

module specify11;
  reg c = 0, d = 0;
  wire q;
  cell1 u(c, d, q);
  initial begin
    #1 d = 1;             // No reference event yet
    #1 d = 0;
    #8 c = 1; d = 1;      // At the same time
    #5 d = 0;
    #0 d = 1;             // At the limit
    #1 d = 0;
    #1 d = 1;             // 7 ns after the clock
    #2 d = 0;             // 9 ns
    #1 c = 0; #1 c = 1;
    #3 d = 1;             // New reference event
    #10 $display("end %b", q);
  end
endmodule
