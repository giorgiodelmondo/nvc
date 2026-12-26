module vsens1;
  reg [7:0] mem [0:3];
  reg [3:0][7:0] vec;
  reg [1:0] i;
  reg [2:0] j;
  wire [3:0] a = mem[i][3:0];
  wire [3:0] b = mem[i][j +: 4];
  wire [3:0] c = vec[i][7:4];
  reg [3:0] d;
  reg failed = 0;
  integer n;

  always @(mem[i][3:0]) d = mem[i][3:0];

  task check(input [3:0] got, input [3:0] want, input integer id);
    if (got !== want) begin
      $display("FAILED %0d: got %h want %h", id, got, want);
      failed = 1;
    end
  endtask

  initial begin
    for (n = 0; n < 4; n = n + 1) mem[n] = n * 8'h11;
    vec = 32'h76543210; i = 0; j = 0;
    #1 check(a, 0, 1); check(b, 0, 2); check(c, 1, 3);
    i = 2;   // Only the index of the inner select changes
    #1 check(a, 2, 4); check(b, 2, 5); check(c, 5, 6); check(d, 2, 7);
    i = 3;
    #1 check(a, 3, 8); check(b, 3, 9); check(c, 7, 10); check(d, 3, 11);
    j = 1;
    #1 check(b, 9, 12);
    if (!failed) $display("PASSED");
  end
endmodule
