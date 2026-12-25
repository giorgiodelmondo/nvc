module vport2_ff #(parameter W = 4) (
    input  logic         clk,
    input  logic [W-1:0] d,
    output logic [W-1:0] q = 0 );
  always_ff @(posedge clk) q <= d;
endmodule

module vport2_inc (input [3:0] a, output [3:0] y, output c);
  assign {c, y} = a + 5'd1;
endmodule

module vport2_tri (input [1:0] en, input [1:0] d, output y);
  assign y = en[0] ? d[0] : 1'bz;
  assign y = en[1] ? d[1] : 1'bz;
endmodule

module vport2_mid (input logic clk, input logic [3:0] a,
                   output logic [3:0] y, output logic c);
  vport2_inc u (.a(a), .y(y), .c(c));   // Variable output port
endmodule

module vport2;
  typedef struct packed { logic v; logic [3:0] d; } bus_t;

  logic       clk = 0;
  logic [3:0] a, q1, y1, y2;
  logic       c1, c2, t;
  logic [7:0] split;
  logic [2:0] hi;
  logic [4:0] lo;
  logic [3:0] mem [0:1];
  bit   [3:0] two;
  bus_t       bus;
  logic [1:0] en = 0;
  int         changes = 0;

  vport2_ff         u1 (clk, a, q1);
  vport2_inc        u2 (.a(q1), .y(y1), .c(c1));
  vport2_ff         u3 (.clk(clk), .d(a), .q(split[3:0]));
  vport2_ff         u4 (.clk(clk), .d(q1), .q(split[7:4]));
  vport2_ff  #(8)   u5 (.clk(clk), .d({a, q1}), .q({hi, lo}));
  vport2_ff         u6 (.clk(clk), .d(a), .q(mem[1]));
  vport2_inc        u7 (.a(a), .y(bus.d), .c(bus.v));
  vport2_ff         u8 (.clk(clk), .d(a), .q(two));
  vport2_tri        u9 (.en(en), .d(2'b01), .y(t));
  vport2_mid        u10 (.clk(clk), .a(q1), .y(y2), .c(c2));

  always @(q1) changes++;

  task check(input int id, input logic [7:0] value, input logic [7:0] want);
    if (value !== want) begin
      $display("FAILED %0d: %b != %b", id, value, want);
      $finish;
    end
  endtask

  initial begin
    #1;
    check(1, q1, 0);
    check(2, y1, 1);
    a = 4'hf;
    #1;
    check(3, bus, 5'h10);
    #1 clk = 1;
    #1;
    check(4, q1, 4'hf);
    check(5, {c1, y1}, 5'h10);
    check(6, split, 8'h0f);
    check(7, {hi, lo}, 8'hf0);
    check(8, mem[1], 4'hf);
    check(9, two, 4'hf);
    check(10, {c2, y2}, 5'h10);
    a = 3;
    clk = 0;
    #1 clk = 1;
    #1;
    check(11, q1, 3);
    check(12, {c1, y1}, 5'h04);
    check(13, split, 8'hf3);
    check(14, {hi, lo}, 8'h3f);
    check(15, mem[1], 3);
    check(16, bus, 5'h04);
    check(17, {c2, y2}, 5'h04);

    // The net inside the instance is resolved
    check(18, t, 1'bz);
    en = 1;
    #1 check(19, t, 1);
    en = 3;
    #1 check(20, t, 1'bx);
    en = 2;
    #1 check(21, t, 0);

    a = 4'bx;
    clk = 0;
    #1 clk = 1;
    #1 check(22, two, 0);

    $display("PASSED");
    $finish;
  end
endmodule
