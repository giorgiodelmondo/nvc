`timescale 1ns/1ns
module live3;
   parameter WIDE = 150000;    // More than the size of any buffer

   integer          n = 0, i, file, lines, code;
   real             r = 0;
   reg [WIDE-1:0]   wide = 0;
   reg [8*40-1:0]   line;

   initial begin
      #1 r = 0.1;
      #1 r = -1.0e-300;
      #1 r = 123456789.0;
      #1 wide = {WIDE{1'b1}};
      #1 wide[0] = 1'bx;

      // Values appear in the file while the simulation is running
      for (i = 0; i < 5000; i = i + 1)
        #1 n = n + 1;

      lines = 0;
      file = $fopen("live3.lvw", "r");
      code = $fgets(line, file);
      while (code != 0) begin
         code = $fgets(line, file);
         if (code != 0 && line[7:0] == 8'h0a)
           lines = lines + 1;
      end
      $fclose(file);

      // At most 4096 bytes are missing
      if (lines < 2 * 5000 - 300) $display("only %0d lines", lines);
      else $display("PASSED");

      $finish;
   end
endmodule
