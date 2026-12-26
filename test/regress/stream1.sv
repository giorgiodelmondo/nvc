// Streaming operators
module stream1;
   reg [31:0]  a, y;
   reg [7:0]   b, c, d, e;
   reg [34:0]  w;
   reg [9:0]   t10;
   reg [15:0]  h;
   reg [255:0] big, bo;
   reg [259:0] bg, bp;
   logic [7:0] arr [0:3];
   int         in, fails = 0;

   typedef struct packed { logic [7:0] x, z; } pair_t;
   pair_t s;

   localparam [31:0] LP = {<<8{32'h01020304}};

   wire [31:0] nw;
   wire [7:0]  n1, n2;
   assign nw = {<<8{a}};
   assign {<<4{n1, n2}} = h;

   function [31:0] rev(input [31:0] v);
      rev = {<<{v}};
   endfunction

   task check(input int line, input [259:0] value, input [259:0] expect_);
      if (value !== expect_) begin
         $display("FAILED line %0d: %h expected %h", line, value, expect_);
         fails++;
      end
   endtask

   initial begin
      a = 32'h01020304;
      h = 16'habcd;

      // Reverse the slices of the source
      y = {<<8{a}};
      check(1, y, 32'h04030201);
      y = {<<{a}};
      check(2, y, 32'h20c04080);
      y = {<<4{a}};
      check(3, y, 32'h40302010);
      y = {<<16{a}};
      check(4, y, 32'h03040102);
      y = {<<byte{a}};
      check(5, y, 32'h04030201);
      y = {>>8{a}};
      check(6, y, 32'h01020304);
      y = {>>{a[7:0], a[31:8]}};
      check(7, y, 32'h04010203);

      // The result is at the left of a wider target
      w = {<<8{a}};
      check(8, w, {32'h04030201, 3'b0});
      t10 = 10'b1100110101;
      y = {<<4{t10}};
      check(9, y, {10'b0101001111, 22'b0});

      // Split the source between the targets
      {<<8{b, c, d, e}} = a;
      check(10, {b, c, d, e}, 32'h04030201);
      {>>{b, c, d, e}} = a;
      check(11, {b, c, d, e}, 32'h01020304);
      {>>{b, c}} = 32'haabbccdd;
      check(12, {b, c}, 16'haabb);

      // Longer than a machine word
      for (int i = 0; i < 32; i++)
         big[i * 8 +: 8] = i + 1;
      bo = {<<8{big}};
      for (int i = 0; i < 32; i++)
         check(100 + i, bo[i * 8 +: 8], 32 - i);
      {<<8{big}} = bo;
      for (int i = 0; i < 32; i++)
         check(200 + i, big[i * 8 +: 8], i + 1);

      // Unpacking is the inverse also if the last slice is not complete
      bg = {big, 4'ha};
      bp = {<<8{bg}};
      bg = 0;
      {<<8{bg}} = bp;
      check(13, bg, {big, 4'ha});

      // Unknown bits, arrays and structures
      y = {<<8{8'h11, 16'h2233, 8'h4x}};
      check(14, y, 32'h4x332211);
      arr = '{1, 2, 3, 4};
      y = {>>{arr}};
      check(15, y, 32'h01020304);
      y = {<<8{arr}};
      check(16, y, 32'h04030201);
      {>>{arr}} = 32'ha1b2c3d4;
      check(17, {arr[0], arr[3]}, 16'ha1d4);
      in = {<<8{a}};
      check(18, in, 32'h04030201);
      s = {<<8{h}};
      check(19, s, 16'hcdab);
      {<<8{s}} = h;
      check(20, {s.x, s.z}, 16'hcdab);

      // Constant, function, nested and cast
      check(21, LP, 32'h04030201);
      check(22, rev(a), 32'h20c04080);
      y = {<<8{{<<4{a}}}};
      check(23, y, 32'h10203040);
      check(24, 32'({<<8{a}}), 32'h04030201);

      // Other assignments
      {<<8{b, c}} <= h;
      #1 check(25, {b, c}, 16'hcdab);
      check(26, nw, 32'h04030201);
      check(27, {n1, n2}, 16'hdcba);
      a = 32'h55667788;
      #1 check(28, nw, 32'h88776655);

      if (fails == 0)
         $display("PASSED");
   end
endmodule
