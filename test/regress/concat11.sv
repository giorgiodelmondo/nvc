// Arrays as operands of a concatenation for an array of fixed size

module concat11;
   typedef int t3[3];

   int          da[] = '{1, 2, 3};
   int          q[$] = '{4, 5};
   int          f2[2] = '{5, 6};
   logic [7:0]  b2[2] = '{8'h1, 8'h2};
   string       s1[] = '{"a", "b"};
   real         r1[2] = '{1.5, 2.5};
   int          fixed[5], g[3], h[1:3], m[2][2];
   logic [7:0]  b[4];
   string       s[3];
   real         r[3];
   t3           t;
   int          qq[$][$];
   int errors = 0;

   task check(string got, string expect);
      if (got != expect) begin
         $display("FAILED -- got %s expected %s", got, expect);
         errors++;
      end
   endtask

   initial begin
      g = {f2, 7};
      check($sformatf("%p", g), "'{5,6,7}");
      h = {7, f2};
      check($sformatf("%p", h), "'{7,5,6}");
      check($sformatf("%0d %0d", h[1], h[3]), "7 6");
      fixed = {q, da};
      check($sformatf("%p", fixed), "'{4,5,1,2,3}");
      fixed = {da, {}, q};
      check($sformatf("%p", fixed), "'{1,2,3,4,5}");
      b = {b2, b2};
      check($sformatf("%p", b), "'{1,2,1,2}");
      m = {f2, f2};
      check($sformatf("%p", m), "'{'{5,6},'{5,6}}");
      s = {s1, "c"};
      check($sformatf("%p", s), "'{\"a\",\"b\",\"c\"}");
      r = {0.5, r1};
      check($sformatf("%p", r), "'{0.5,1.5,2.5}");
      t = {f2, 3};
      check($sformatf("%p", t), "'{5,6,3}");
      // An empty queue does not add an element
      q = {q, {}};
      check($sformatf("%p", q), "'{4,5}");
      q = {{}, 7, {}};
      check($sformatf("%p", q), "'{7}");
      s1 = {s1, {}, ""};
      check($sformatf("%p", s1), "'{\"a\",\"b\",\"\"}");
      qq = {{}, {1, 2}};
      check($sformatf("%p", qq), "'{'{},'{1,2}}");

      if (errors == 0)
        $display("PASSED");
   end
endmodule
