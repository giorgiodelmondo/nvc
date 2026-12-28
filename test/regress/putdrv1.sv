// Continuous assignments to nets and variables of different sizes with
// one driver, and the cases where the value of the driver is not the
// value of the net
module buffer #(parameter N = 1) (input [N-1:0] i, output [N-1:0] o);
   assign o = i;
endmodule

module putdrv1;
   reg  [16:0] r = 0;
   reg         en = 0;
   integer     errors = 0;
   event       sample;

   // Different numbers of bytes
   generate
      for (genvar g = 1; g <= 17; g++) begin : sizes
         wire  [g-1:0] w;
         logic [g-1:0] v;
         wire  [g-1:0] p;
         assign w = r[g-1:0];
         assign v = ~r[g-1:0];
         buffer #(g) u(r[g-1:0], p);
         integer changes = 0;
         always @(w) changes = changes + 1;
         always @(sample) begin
            if (w !== r[g-1:0] || v !== ~r[g-1:0] || p !== r[g-1:0]) begin
               $display("%0t %0d: %b %b %b %b", $time, g, r, w, v, p);
               errors = errors + 1;
            end
         end
      end
   endgenerate

   wire       (weak1, weak0) weak = r[0];
   wire       pulled = r[1];
   pullup     (pulled);
   wire [1:0] two;
   assign two = en ? r[1:0] : 2'bz;
   assign two = en ? 2'bz : r[3:2];
   wand       w_and = r[0];
   tri1       t1 = en ? r[0] : 1'bz;
   supply0    s0;
   wire [3:0] part;
   assign part[1:0] = r[1:0];
   assign part[3:2] = ~r[1:0];
   wire [3:0] late;
   assign #2 late = r[3:0];
   wire       left, right;
   assign left = r[4];
   tranif1    (left, right, en);

   task check(input [3:0] number, input ok);
      if (!ok) begin
         $display("%0t check %0d failed", $time, number);
         errors = errors + 1;
      end
   endtask

   initial begin
      for (int i = 0; i < 17; i++) begin
         #5 r = 17'b1 << i;
         #5 -> sample;
         #5 r = ~(17'b1 << i);
         #5 -> sample;
      end
      #5 r = 17'h0_0005;
      #5;
      -> sample;
      check(1, sizes[17].changes == 36);
      check(2, weak === 1 && pulled === 0 && w_and === 1);
      check(3, two === 2'b01 && t1 === 1 && part === 4'b1001);
      check(4, late === 4'b0101 && left === 0 && right === 1'bz);
      en = 1;
      r = 17'h1_ffd2;
      #1 check(5, two === 2'b10 && t1 === 0 && part === 4'b0110);
      check(6, left === 1 && right === 1 && late === 4'b0101);
      #5 check(7, late === 4'b0010);

      // The driver changes while the net is forced
      force sizes[5].w = 5'b10101;
      force sizes[9].v = 9'h0aa;
      #1 r = 17'h0_0003;
      #1 check(8, sizes[5].w === 5'b10101 && sizes[9].v === 9'h0aa);
      release sizes[5].w;
      release sizes[9].v;
      #1 check(9, sizes[5].w === 5'b00011 && sizes[9].v === 9'h1fc);
      r = 17'h1_f0f0;
      #1 check(10, sizes[5].w === 5'b10000 && sizes[9].v === 9'h10f);

      // A part of the net is forced
      force sizes[8].w[2] = 1'b1;
      r = 17'h0;
      #1 check(11, sizes[8].w === 8'h04);
      release sizes[8].w[2];
      #1 check(12, sizes[8].w === 8'h00);
      -> sample;
      r = 17'bx;
      #1 check(13, sizes[8].w === 8'hxx && left === 1'bx && right === 1'bx);
      -> sample;
      #1 r = 17'bz;
      #1 check(14, sizes[3].w === 3'bzzz && pulled === 1 && s0 === 0);
      #5;
      if (errors == 0) $display("PASSED");
      else $display("FAILED %0d", errors);
      $finish;
   end
endmodule
