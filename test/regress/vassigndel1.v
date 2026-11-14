// Rise, fall and turn-off delays on continuous assignments
`timescale 1ns/1ps
module vassigndel1;
  reg       rst = 1, en = 0;
  reg [3:0] d = 4'h0;
  wire      locked;
  wire [3:0] q, t;

  assign #(100, 0) locked = rst ? 1'b0 : 1'b1;
  assign #(5, 2) q = d;
  assign #(3, 4, 7) t = en ? d : 4'bz;

  initial begin
    #10 rst = 0;
    #50 if (locked !== 1'b0) $display("FAILED locked early %b", locked);
    #51 if (locked !== 1'b1) $display("FAILED locked late %b", locked);
    rst = 1;
    #0.5 if (locked !== 1'b0) $display("FAILED locked fall %b", locked);

    d = 4'h5;                 // Rise delay 5
    #4 if (q !== 4'h0) $display("FAILED q rise early %h", q);
    #2 if (q !== 4'h5) $display("FAILED q rise %h", q);
    d = 4'h0;                 // Fall delay 2
    #1 if (q !== 4'h5) $display("FAILED q fall early %h", q);
    #2 if (q !== 4'h0) $display("FAILED q fall %h", q);

    d = 4'h9;
    en = 1;                   // Rise delay 3
    #2 if (t !== 4'bz) $display("FAILED t rise early %h", t);
    #2 if (t !== 4'h9) $display("FAILED t rise %h", t);
    en = 0;                   // Turn-off delay 7
    #6 if (t !== 4'h9) $display("FAILED t off early %h", t);
    #2 if (t !== 4'bz) $display("FAILED t off %h", t);

    $display("PASSED");
  end
endmodule
