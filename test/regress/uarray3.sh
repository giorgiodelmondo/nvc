set -xe

# Whole unpacked arrays and structures which are not compatible

cat >bad1.sv <<'END'
module bad1;
  logic [7:0] a [4], b [3], m [4][2];
  logic [6:0] c [4];
  logic [31:0] w;
  initial begin
    a = b;
    a = c;
    a = m;
    w = a;
    a = w;
    a = a + 1;
    if (a) w = 0;
    w = {a, a};
  end
endmodule
END

cat >bad2.sv <<'END'
module bad2;
  typedef struct { logic a; int b; } s_t;
  typedef struct { logic a; int b; } t_t;
  s_t s;
  t_t t;
  logic [32:0] w;
  function void f(s_t x); endfunction
  initial begin
    s = t;
    w = s;
    s = w;
    s = s + 1;
    if (s) w = 0;
    w = {s};
    f(t);
  end
endmodule
END

cat >bad3.sv <<'END'
module sub #(parameter N = 3) (input logic [7:0] a [4]);
  logic [7:0] b [N];
  initial #1 b = a;
endmodule

module good3;
  logic [7:0] a [4];
  sub #(4) u (a);
endmodule

module bad3;
  logic [7:0] a [4];
  sub u (a);
endmodule
END

cat >bad4.sv <<'END'
module bad4;
  int a [3];
  initial a = '{1, 2};
endmodule
END

cat >bad5.sv <<'END'
module bad5;
  typedef struct { real r; int i; } s_t;
  s_t s;
  initial s.i = 1;
endmodule
END

cat >bad6.sv <<'END'
module bad6;
  typedef struct packed { logic v [2]; } p_t;
endmodule
END

cat >bad7.sv <<'END'
module bad7;
  real a [2], b [2];
  initial a = b;
endmodule
END

! nvc -a bad1.sv 2>err1.txt
! nvc -a bad2.sv 2>err2.txt
nvc -a bad3.sv -e good3 -r good3
! nvc -e bad3 -r bad3 2>err3.txt
nvc -a bad4.sv
! nvc -e bad4 -r bad4 2>err4.txt
nvc -a bad5.sv
! nvc -e bad5 2>err5.txt
! nvc -a bad6.sv 2>err6.txt
! nvc -a bad7.sv 2>err7.txt
cat err?.txt

grep "array with 3 elements is not compatible with an array with 4" err1.txt
grep "elements of 7 bits is not compatible with an array with elements of 8" err1.txt
grep "2 unpacked dimensions is not compatible with an array with 1" err1.txt
[ $(grep -c "not compatible with a value which is not an array" err1.txt) = 2 ]
grep "cannot be an operand of this operator" err1.txt
[ $(grep -c "an unpacked array cannot be used as a whole here" err1.txt) = 3 ]
[ $(grep -c "they are different structure types" err2.txt) = 2 ]
grep "value of type 'struct' is not compatible with 'logic'" err2.txt
grep "value of type 'logic' is not compatible with 'struct'" err2.txt
grep "invalid operands for binary expression" err2.txt
grep "value of type 'struct' cannot be used as a condition" err2.txt
grep "value of type 'struct' cannot be used in a concatenation" err2.txt
grep "total of 32 bits is not compatible with an array with a total of 24" err3.txt
grep "expected 3 elements in assignment pattern but have 2" err4.txt
grep "member 'r' of an unpacked structure cannot have this type" err5.txt
grep "member 'v' of a packed structure cannot be an unpacked array" err6.txt
grep "with elements of this type cannot be used as a whole" err7.txt
