// Assignment pattern on the left hand side: see 1800-2023 section 10.9
module pattern6;
  typedef struct packed { logic [3:0] hi; logic [7:0] lo; } pair_t;
  typedef struct { int n; string s; } rec_t;
  parameter N = 3;

  int       p[2] = '{4, 5};
  int       q[N:1] = '{7, 8, 9};
  int       m[0:1][0:1] = '{'{1, 2}, '{3, 4}};
  int       a, b, c, fails = 0;
  pair_t    s = '{4'h5, 8'h6c};
  rec_t     t = '{12, "text"};
  string    str;
  logic [3:0] h;
  logic [7:0] l;
  int       r[2];

  task check(input int line, bit ok);
    if (!ok) begin
      $display("line %0d failed", line);
      fails++;
    end
  endtask

  initial begin
    '{a, b} = p;
    check(`__LINE__, a == 4 && b == 5);
    '{a, b, c} = q;
    check(`__LINE__, a == 7 && b == 8 && c == 9);
    '{h, l} = s;
    check(`__LINE__, h == 5 && l == 8'h6c);
    '{a, str} = t;
    check(`__LINE__, a == 12 && str == "text");
    '{a, b} = '{b, a};
    check(`__LINE__, a == 8 && b == 12);
    '{p[1], p[0]} = p;
    check(`__LINE__, p[0] == 5 && p[1] == 4);
    if (fails == 0) '{a, r[1]} = p; else a = 0;
    check(`__LINE__, a == 5 && r[1] == 4);
    '{p[0], p[1]} <= '{p[1], p[0]};
    '{a, b} <= p;
    check(`__LINE__, p[0] == 5 && a == 5 && b == 12);
    #1 check(`__LINE__, p[0] == 4 && p[1] == 5 && a == 5 && b == 4);
    if (fails == 0) $display("PASSED");
  end
endmodule
