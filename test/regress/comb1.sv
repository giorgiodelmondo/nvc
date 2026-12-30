// Combinational procedures which first assign a default value and read the
// outputs of each other
module comb1;
   logic a = 0, b = 0, evict, rd, x;
   int   na = 0, nw = 0, npulse = 0, ne = 0, nl = 0;

   always_comb begin
      evict = 1'b0;
      x = 0;
      if (a) evict = 1'b1;
      if (rd) x = 1;
   end

   always_comb begin
      rd = 1'b0;
      if (evict | b) rd = 1'b1;
   end

   always @(evict) na++;

   // The whole and then parts of a vector
   logic [199:0] v, w;
   always_comb begin
      v = '0;
      v[3:0] = {4{a}};
      v[150+:2] = {2{b}};
   end
   assign w = v;
   always @(w) nw++;

   // Same for a latch
   logic en = 0, d = 0, q;
   always_latch if (en) begin q = 0; q = d; end
   always @(q) nl++;

   // The pulse of another procedure is an event
   logic p = 0;
   always @(posedge p) npulse++;

   // Named events are not values
   event e;
   always @(e) ne++;
   always_comb if (a) -> e;

   initial begin
      #1;
      if ({evict, rd, x} !== 3'b000) $fatal(1, "1: %b%b%b", evict, rd, x);
      na = 0; nw = 0; nl = 0; ne = 0;
      a = 1; en = 1; d = 1;
      #1;
      if ({evict, rd, x} !== 3'b111) $fatal(1, "2: %b%b%b", evict, rd, x);
      if (w !== 200'hf || na !== 1 || nw !== 1 || nl !== 1 || ne !== 1)
         $fatal(1, "2: %h %0d %0d %0d %0d", w, na, nw, nl, ne);
      b = 1;
      #1;
      if ({evict, rd, x} !== 3'b111) $fatal(1, "3: %b%b%b", evict, rd, x);
      if (w !== (200'h3 << 150 | 200'hf) || na !== 1 || nw !== 2)
         $fatal(1, "3: %h %0d %0d", w, na, nw);
      p = 1; #0 p = 0; #0 p = 1;
      a = 0;
      #1;
      if ({evict, rd, x} !== 3'b011) $fatal(1, "4: %b%b%b", evict, rd, x);
      if (npulse !== 2 || na !== 2) $fatal(1, "4: %0d %0d", npulse, na);
      $display("PASSED");
   end
endmodule
