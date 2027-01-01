// All the gates of an array drive the same net
module vgatearr2;
  reg [2:0] data, en;
  reg one;
  wire bus, both, tri_bus, sw, weak, slow;
  integer errors;

  buf b1 [1:0] (bus, data[1:0]);
  and a1 [2:0] (both, data, one);
  bufif1 t1 [2:0] (tri_bus, data ^ 3'b000, en);
  nmos n1 [0:2] (sw, data, en);
  buf (strong0, pull1) w1 [1:0] (weak, data[1:0]);
  not #(5) s1 [1:0] (slow, data[1:0]);

  task check;
    input [5:0] expected;
    if ({bus, both, tri_bus, sw, weak, slow} !== expected) begin
      errors = errors + 1;
      $display("%0t: got %b expected %b", $time,
               {bus, both, tri_bus, sw, weak, slow}, expected);
    end
  endtask

  initial begin
    errors = 0;
    data = 3'b000; en = 3'b000; one = 1;
    #10 check(6'b00zz01);
    data = 3'b111;
    #4 check(6'b11zz11);
    #6 check(6'b11zz10);
    data = 3'b001;
    #10 check(6'bxxzz0x);
    en = 3'b001;
    #10 check(6'bxx110x);
    en = 3'b110;
    #10 check(6'bxx000x);
    en = 3'b011; one = 0;
    #10 check(6'bx0xx0x);
    data = 3'b011; one = 1;
    #10 check(6'b1x1110);
    if (errors == 0) $display("PASSED");
  end
endmodule
