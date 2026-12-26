set -xe

# Wrong arguments of the bit vector and array query functions and patterns
# in conditional expressions which are not valid

cat >bad1.sv <<'END'
module bad1;
  real r;
  logic x;
  logic [3:0] a;
  int n;
  initial begin
    x = $onehot(r);
    x = $onehot0(x, x);
    n = $countbits(a);
    n = $size();
    n = $dimensions(a, 1);
  end
endmodule
END

cat >bad2.sv <<'END'
module bad2;
  typedef struct packed { logic a; logic b; } p_t;
  p_t x;
  logic s;
  initial x = s ? '{a: 1, c: 0} : x;
  initial x = x + (s ? '{1, 0} : x);
endmodule
END

cat >bad3.sv <<'END'
module bad3;
  logic [3:0] a;
  int n = 1;
  initial n = $size(a, n);
endmodule
END

! nvc -a bad1.sv 2>err1.txt
! nvc -a bad2.sv 2>err2.txt
nvc -a bad3.sv
! nvc -e bad3 -r bad3 2>err3.txt
cat err1.txt err2.txt err3.txt

grep "argument of system function '\$onehot' cannot be real" err1.txt
grep "system function '\$onehot0' takes one argument" err1.txt
grep "system function '\$countbits' takes at least two arguments" err1.txt
grep "system function '\$size' takes one or two arguments" err1.txt
grep "system function '\$dimensions' takes one argument" err1.txt
grep "struct or union has no field 'c'" err2.txt
grep "cannot determine type of assignment pattern" err2.txt
grep "the dimension must be a constant" err3.txt
