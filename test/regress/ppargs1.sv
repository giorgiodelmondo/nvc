// Macros in the arguments of macros and line directives
`pragma my_tool option 
`define ADD(a, b)  (a + b)
`define ADD3(x)    `ADD(x, 3)
`define STR(s) `"s`"
`define JOIN(a, b) a``b
`define J2(x) `JOIN(x, _q)
`define DEF(a, b = `ADD(1, 1)) (a * b)
`define TWICE(x) `ADD(`ADD(x, x), `ADD3(x))
`define CHK(n, c) if (!(c)) begin $display("FAIL %0d", n); bad++; end
`define ASSERT_EQ(a, b, msg) if ((a) != (b)) begin $display("FAIL %s %0d %0d", msg, a, b); bad++; end
`define FIELD(x) x.a
`define NAME foo
`define LINE `__LINE__
module ppargs1;
  int bad = 0, foo_q = 7, x = 2, n;
  struct packed {logic [3:0] a;} s;
  initial begin
    s = 4'd5;
    `CHK(1, `ADD3(5) == 8)
    `CHK(2, `ADD(1, `ADD(2, 3)) == 6)
    `CHK(3, `TWICE(2) == 9)
    `CHK(4, `J2(foo) == 7)
    `CHK(5, `J2(`NAME) == 7)
    `CHK(6, `DEF(4) == 8)
    `CHK(7, `ADD(x, `FIELD(s)) == 7)
    `CHK(8, `STR(ab) == "ab")
    `ASSERT_EQ(`ADD3(x), 5, {"a,b", "c)"})
    `CHK(9, `ADD({1'b0, 1'b1}, `ADD((3), x)) == 6)
    n = `LINE; `CHK(10, n == 30)
    n = `ADD(`__LINE__, 0); `CHK(11, n == 31)
`line 100 "other.sv" 0
    `CHK(12, `__LINE__ == 100)
    `CHK(13, `__FILE__ == "other.sv")
    if (bad != 0) $fatal(1, "%0d checks failed", bad); $display("PASSED"); $finish;
  end
endmodule
