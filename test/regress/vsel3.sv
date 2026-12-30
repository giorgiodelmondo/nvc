// Selects of a concatenation and other small parts of the language
macromodule sub(input logic [7:0] i, output logic [7:0] o);
   assign o = ~i;
endmodule

module vsel3;
   logic [7:0]  b = 8'b10101100, c = 8'b01010011;
   logic [3:0]  a;
   logic [15:0] w;
   logic [7:0]  o;
   int          n = 5;
   localparam logic [3:0] P = {8'h12, 8'h34}[11:8];

   sub u (.i({b, c}[8 +: 8]), .o(o));

   wire [3:0] net = {c, b}[n -: 4];

   initial begin
      a = {b, c}[9:6];
      if (a !== 4'b0001) $fatal(1, "1: %b", a);
      a = {b, c}[n];
      if (a !== 4'b0000) $fatal(1, "2: %b", a);
      a = {b, c}[n + 1];
      if (a !== 4'b0001) $fatal(1, "3: %b", a);
      w = {b, c}[n +: 9];                  // No extension of the sign
      if (w !== 16'b0000000_101100010) $fatal(1, "4: %b", w);
      w = {b, c}[15 -: 3];
      if (w !== 16'b101) $fatal(1, "5: %b", w);
      w = {2{c}}[11:4];
      if (w !== 16'h0035) $fatal(1, "6: %h", w);
      a = {b, c}[17:14];                   // Partly outside
      if (a !== 4'bxx10) $fatal(1, "7: %b", a);
      if (P !== 4'h2) $fatal(1, "8: %h", P);
      if (32'dx__ !== 'x || 8'dz_ !== 8'hzz) $fatal(1, "9");
      #1;
      if (o !== 8'b01010011) $fatal(1, "10: %b", o);
      if (net !== 4'b1011) $fatal(1, "11: %b", net);
      n = 7;
      #1;
      if (net !== 4'b1010) $fatal(1, "12: %b", net);
      $display("PASSED");
   end
endmodule
