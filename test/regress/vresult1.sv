// Results that depend on the width or type of an operand
module defport(input wire [3:0] p = 4'h7, output wire [3:0] y);
  assign y = p;
endmodule

module vresult1;
  typedef struct packed { logic [3:0] a; logic [2:0] b; } pair_t;
  localparam pair_t S[2] = '{'{4'd1, 3'd2}, '{4'd3, 3'd4}};
  parameter string P = "abc";
  parameter FMT = "x=%0d";
  specparam [3:0] SA = 5'b10101, SB = 5'b11010;
  specparam SC = 5'b10011;

  int errors = 0;
  event e;
  logic [7:0] q = 0;
  logic [63:0] count = 64'h1_0000_0000;
  logic signed [63:0] m64 = -1;
  logic signed [64:0] m65 = -3;
  logic signed [2047:0] m2048 = -5;
  logic [31:0] v32;
  real big = 12456789012345678912345.5;
  integer i;
  int arr[4], idx = 1, bb = 2;
  string s;
  logic scalar;
  wire [3:0] o1;

  defport u1(, o1);

  task check(bit ok, int nth);
    if (!ok) begin
      $display("FAILED %0d", nth);
      errors++;
    end
  endtask

  initial begin
    // The count has more than 32 bits
    q <= repeat (count) @(e) 7;
    #1 ->e;
    #1 ->e;
    #1 check(q == 0, 1);
    fork
      repeat (count) #1;
      #5;
    join_any
    check($time == 8, 2);
    disable fork;

    check(o1 == 7, 3);

    check(P['x] == 0 && P[i] == 0 && P[0] == "a", 4);
    check(SA == 5 && SB == 10 && SC == 19, 5);

    s = $sformatf("%.0f %.0f %.0f", m64, m65, m2048);
    check(s == "-1 -3 -5", 6);

    // The low bits of a value which does not fit in 64 bits
    v32 = big;
    check(v32 == 32'he5400000, 7);
    v32 = -big;
    check(v32 == 32'h1ac00000, 8);
    v32 = 12456789012345678912345.5;
    check(v32 == 32'he5400000, 9);
    v32 = -1.5;
    check(v32 == 32'hfffffffe, 10);

    // The delay has a side effect
    arr[idx++] <= #(bb--) 6;
    #3 check(arr[1] == 6 && idx == 2 && bb == 1, 11);

    check($dimensions(S) == 2 && $size(S, 2) == 7 && $left(S, 2) == 6, 12);
    check($dimensions(scalar) == 0 && $dimensions(S[0]) == 1, 13);

    s = $sformatf(FMT, 5);
    check(s == "x=5", 14);

    if (errors == 0)
      $display("PASSED");
    $finish;
  end
endmodule
