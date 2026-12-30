// Values for a data type in an assignment pattern, also for real numbers

module pattern9;
   typedef struct { int a; real r; string s; } st_t;
   typedef struct { int a; real r; } sr_t;
   typedef struct { int a; string s; } ss_t;
   typedef struct { shortreal f; real r; int i; byte b; } sb_t;
   typedef struct { int a[2]; real r[2]; string s[2]; sr_t n; } sn_t;

   st_t   st;
   sr_t   sr;
   ss_t   ss;
   sb_t   sb;
   sn_t   sn;
   real   rr[3];
   string sa[2];
   int errors = 0;

   task check(string got, string expect);
      if (got != expect) begin
         $display("FAILED -- got %s expected %s", got, expect);
         errors++;
      end
   endtask

   initial begin
      sr = '{int: 3, real: 2.5};
      check($sformatf("%p", sr),
            "'{a:3,r:2.5}");
      ss = '{int: 3, string: "xy"};
      check($sformatf("%p", ss),
            "'{a:3,s:\"xy\"}");
      st = '{int: 3, real: 2.5, string: "xy"};
      check($sformatf("%p", st),
            "'{a:3,r:2.5,s:\"xy\"}");
      st = '{3, 2.5, "xy"};
      check($sformatf("%p", st),
            "'{a:3,r:2.5,s:\"xy\"}");
      sr = '{real: 1, default: 4};
      check($sformatf("%p", sr),
            "'{a:4,r:1}");
      sb = '{shortreal: 0.5, real: 0.25, default: 7};
      check($sformatf("%p", sb),
            "'{f:0.5,r:0.25,i:7,b:7}");
      sn = '{int: 1, real: 1.5, string: "q"};
      check($sformatf("%p", sn),
            "'{a:'{1,1},r:'{1.5,1.5},s:'{\"q\",\"q\"},n:'{a:1,r:1.5}}");
      rr = '{real: 3.5};
      check($sformatf("%p", rr),
            "'{3.5,3.5,3.5}");
      rr = '{default: 3};
      check($sformatf("%p", rr),
            "'{3,3,3}");
      rr = '{0: 1, default: 2.5};
      check($sformatf("%p", rr),
            "'{1,2.5,2.5}");
      sa = '{string: "k"};
      check($sformatf("%p", sa),
            "'{\"k\",\"k\"}");
      sa = '{1: "m", default: "n"};
      check($sformatf("%p", sa),
            "'{\"n\",\"m\"}");
      if (errors == 0)
        $display("PASSED");
   end
endmodule
