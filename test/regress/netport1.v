// The net declaration of a port of the header can have a value
module sub(o, i, p, q, r, s);
  output o;
  input i;
  output p;
  output [3:0] q;
  output r, s;
  wire a = !i;
  wire o = a;
  assign p = a;
  wire [3:0] q = {4{i}};
  reg r = 1'b1;
  wire #2 s = i;
endmodule

module netport1;
  reg i = 1;
  wire o, p, r, s;
  wire [3:0] q;
  reg failed = 0;

  sub u(o, i, p, q, r, s);

  task check(input [7:0] expect);
    if ({o, p, q, r, s} !== expect) begin
      $display("FAILED at %0t: %b %b", $time, {o, p, q, r, s}, expect);
      failed = 1;
    end
  endtask

  initial begin
    #1 check(8'b0011111x);
    i = 0;
    #1 check(8'b1100001x);
    #2 check(8'b11000010);
    if (!failed) $display("PASSED");
  end
endmodule
