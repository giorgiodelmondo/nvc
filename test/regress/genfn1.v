// Generate conditions which use a function declared later
module genfn1;
   localparam L = clog(17);

   function integer clog(input integer v);
      begin
         clog = 0;
         v = v - 1;
         while (v > 0) begin
            clog = clog + 1;
            v = v >> 1;
         end
      end
   endfunction

   reg [7:0] a = 0, b = 0;

   generate
      if (L == 5) begin
         initial a = 1;
      end
      else begin
         initial a = 2;
      end
      case (L)
         4: initial b = 3;
         5: initial b = 4;
         default: initial b = 5;
      endcase
   endgenerate

   initial begin
      #1;
      if (a === 1 && b === 4)
         $display("PASSED");
      else
         $display("FAILED %0d %0d", a, b);
   end
endmodule
