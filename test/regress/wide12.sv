// Large structures of which one member after the other is replaced
module wide12;
   typedef struct packed {
      logic [63:0] pc;
      logic [4:0]  rd;
      logic [2:0]  id;
      logic        valid;
      logic [70:0] data;
   } entry_t;
   typedef struct packed {
      entry_t [31:0] sbe;
      logic [31:0]   issued;
   } table_t;

   function automatic table_t fill(table_t t, int seed);
      table_t r = t;
      for (int i = 0; i < 32; i++) begin
         r.sbe[i].pc = 64'(seed) * i;
         r.sbe[i].rd = 5'(i + seed);
         r.sbe[i].data = {7'h55, r.sbe[i].pc};
         r.issued[i] = i[0];
      end
      return r;
   endfunction

   function automatic table_t twice(table_t t, logic [2:0] id);
      // The original is used again after the change
      table_t a = t, b = t;
      a.sbe[3].id = id;
      b.sbe[3].id = ~a.sbe[3].id;
      b.sbe[4] = a.sbe[3];
      a = a.sbe[3].id == id ? a : b;
      return {a.sbe[31:16], b.sbe[15:0], a.issued ^ b.issued};
   endfunction

   table_t q, n, c;
   int     sel = 5;

   always_comb begin
      n = q;
      n.sbe[sel].valid = 1;
      n.sbe[sel] = '{pc: 64'h1234, rd: 5'd7, id: 3'd2, valid: 1'b1, data: '1};
      n.issued[sel] = 1'b0;
   end

   initial begin
      q = 'x;
      for (int k = 1; k < 200; k++) begin
         q = fill(q, k);
         c = twice(q, 3'(k));
         #1;
         if (q.sbe[9].pc !== 64'(k * 9) || q.sbe[31].rd !== 5'(31 + k)
             || q.sbe[17].data !== {7'h55, 64'(k * 17)}
             || q.issued !== 32'haaaaaaaa || q.sbe[2].valid !== 1'bx)
            $fatal(1, "fill %0d %p", k, q.sbe[9]);
         if (c.sbe[3].id !== ~3'(k) || c.sbe[4].id !== 3'(k)
             || c.sbe[4].pc !== q.sbe[3].pc || c.sbe[20] !== q.sbe[20]
             || c.issued !== 0)
            $fatal(1, "twice %0d %p %p", k, c.sbe[3], c.sbe[4]);
         if (n.sbe[5].pc !== 64'h1234 || n.sbe[5].data !== '1
             || n.sbe[6] !== q.sbe[6] || n.issued !== 32'haaaaaa8a)
            $fatal(1, "comb %0d %h", k, n.issued);
      end
      $display("PASSED");
   end
endmodule
