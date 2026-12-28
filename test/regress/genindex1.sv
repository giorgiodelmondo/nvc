// The index of a generate block or of an instance in an array is any
// constant expression

module cell1 #(parameter int K = 0) (input logic i, output logic o);
  logic [7:0] v = 8'(K);
  assign o = ~i;
endmodule

module genindex1;
  localparam int N = 5;
  function automatic int prev(input int i); return i - 1; endfunction

  logic [N-1:0] a = 5'b10110, b = 5'b01011;
  wire  [N-1:0] sum;
  wire  [7:0]   ring, back;
  wire          cout = add[N-1].c;

  // Ripple carry
  for (genvar i = 0; i < N; i++) begin : add
    wire cin, c;
    if (i == 0) assign cin = 1'b0;
    else        assign cin = add[i-1].c;
    assign {c, sum[i]} = a[i] + b[i] + cin;
  end

  for (genvar i = 0; i < 4; i++) begin : g
    wire [1:0] k = i;
    for (genvar j = 0; j < 2; j++) begin : h
      wire [3:0] m = 4 * j + i;
    end
    assign ring[2*i+:2] = g[(i + 1) % 4].k;
    if (i > 0) begin : p
      assign back[2*i+:2] = g[prev(i)].h[1 - i % 2].m[1:0];
    end
    else assign back[1:0] = g[N-2].h[0].m[1:0];
  end

  wire [3:0] o;
  cell1 u [3:0] (.i(1'b0), .o(o));
  wire [3:0] r;
  for (genvar i = 0; i < 4; i++) begin : q
    assign r[i] = u[3-i].o & (u[N-2-i].v == 0);
  end

  initial begin
    #1;
    if ({cout, sum} !== 6'(5'b10110 + 6'b01011)) $display("FAILED sum %b %b", cout, sum);
    else if (ring !== 8'b00_11_10_01) $display("FAILED ring %b", ring);
    else if (back !== 8'b10_01_00_11) $display("FAILED back %b", back);
    else if (r !== 4'hf) $display("FAILED r %b", r);
    else $display("PASSED");
    $finish;
  end
endmodule
