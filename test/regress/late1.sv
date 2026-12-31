// Nets and variables which are used before their declaration
`default_nettype none
module late1;
   logic [7:0] a = 8'h3c;
   wire [7:0] y, z;
   wire       b;

   assign y = a & late;
   assign z = late[7:4];
   assign b = mem[1][3];

   always @(posedge clk) if (!busy) count <= count + 1;

   wire [7:0] late = ~a;
   logic      clk = 0, busy = 0;
   int        count = 5;
   logic [7:0] mem [4] = '{1, 8, 3, 4};

   if (1) begin : g
      assign w = 1'b1;
      wire w;
   end

   initial begin
      #1 a = 8'h55;
      #1 clk = 1;
      #1 if (y !== 8'h00 || z !== 8'h0a || b !== 1 || count !== 6
             || g.w !== 1) begin
         $display("FAILED %h %h %b %0d %b", y, z, b, count, g.w);
         $finish;
      end
      busy = 1; clk = 0;
      #1 clk = 1;
      #1 if (count === 6) $display("PASSED");
   end
endmodule
