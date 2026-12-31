// A clocked procedure with many blocks and values which are live across
// several of them
module sub (input clk, input en, input [1:0] op, input [9:0] a,
            input [7:0] d, input [9:0] ra, output [7:0] q);
  reg [7:0] r [0:1023];
  assign q = r[ra];

  integer c0 = 0, c1 = 0, c2 = 0;
  reg [7:0] t;

`define ONE(n) \
    if (en) begin \
      if (op == 2'd0) begin \
        if (a == n) begin r[n] <= d; c0 = c0 + 1; end \
        else c1 = c1 + t[0]; \
      end else if (op == 2'd2) begin \
        if (a == n) r[n] <= ~d; \
      end else if (op == 2'd1) \
        r[n] <= r[n] + t; \
      else c2 = c2 + 1; \
    end
`define FOUR(n)  `ONE(n) `ONE(n + 1) `ONE(n + 2) `ONE(n + 3)
`define R16(n)   `FOUR(n) `FOUR(n + 4) `FOUR(n + 8) `FOUR(n + 12)
`define R64(n)   `R16(n) `R16(n + 16) `R16(n + 32) `R16(n + 48)
`define R256(n)  `R64(n) `R64(n + 64) `R64(n + 128) `R64(n + 192)

  always @(posedge clk) begin
    t = d ^ 8'h01;
    `R256(0)
    `R256(256)
  end
endmodule

module bigproc2;
  reg clk = 0, en = 0;
  reg [1:0] op = 0;
  reg [9:0] a = 0, ra = 0;
  reg [7:0] d = 0;
  wire [7:0] q;
  reg [7:0] m [0:511];
  integer i, j, c0 = 0, c1 = 0, c2 = 0, errors = 0;

  sub u (.clk(clk), .en(en), .op(op), .a(a), .d(d), .ra(ra), .q(q));

  task tick;
    begin
      #1 clk = 1;
      #1 clk = 0;
    end
  endtask

  initial begin
    // Give all the registers a value
    en = 1;
    for (i = 0; i < 512; i = i + 1) begin
      a = i; d = i * 7;
      m[i] = d;
      c0 = c0 + 1;
      if (!d[0]) c1 = c1 + 511;
      tick;
    end

    for (i = 0; i < 300; i = i + 1) begin
      en = (i % 5) != 0;
      op = i % 4;
      a = (i * 37) % 600;
      d = i * 13 + 5;
      if (en) begin
        case (op)
          0: begin
            if (a < 512) begin m[a] = d; c0 = c0 + 1; end
            if (!d[0]) c1 = c1 + (a < 512 ? 511 : 512);
          end
          1: for (j = 0; j < 512; j = j + 1) m[j] = m[j] + (d ^ 8'h01);
          2: if (a < 512) m[a] = ~d;
          3: c2 = c2 + 512;
        endcase
      end
      tick;
    end

    for (i = 0; i < 512; i = i + 1) begin
      ra = i;
      #1 if (q !== m[i]) errors = errors + 1;
    end

    if (errors != 0) $display("FAILED %0d registers", errors);
    else if (u.c0 !== c0 || u.c1 !== c1 || u.c2 !== c2)
      $display("FAILED counters %0d %0d %0d expected %0d %0d %0d",
               u.c0, u.c1, u.c2, c0, c1, c2);
    else $display("PASSED");
  end
endmodule
