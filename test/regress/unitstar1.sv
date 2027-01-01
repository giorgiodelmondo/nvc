// Objects of the compilation unit connected by .* and the direction of the
// first port in a header without any
logic [7:0] shared = 8'h21;

module user(input [7:0] shared, output [7:0] y);
  assign y = shared + 1;
endmodule

module both(wire [3:0] io, input en);
  assign io = en ? 4'h6 : 4'hz;
endmodule

module unitstar1;
  int errors = 0;
  `define CHECK(got, want) if ((got) !== (want)) begin errors++; \
    $display("FAILED line %0d: %b /= %b", `__LINE__, got, want); end

  wire [7:0] y;
  user u(.*);

  wire [3:0] io;
  reg en = 0;
  reg [3:0] drive = 4'h9;
  assign io = drive;
  both b(.*);

  initial begin
    #1;
    `CHECK(y, 8'h22)
    shared = 8'h40;
    `CHECK(io, 4'h9)
    drive = 4'hz;
    en = 1;
    #1;
    `CHECK(y, 8'h41)
    `CHECK(io, 4'h6)
    if (errors == 0) $display("PASSED");
  end
endmodule
