set -xe

check () {
  ! nvc -a $1.sv 2>err
  cat err
  grep -F "$1.sv:$2" err
  grep -F "$3" err
}

cat >missing.sv <<EOF
module top;
  class c #(type T, int N = 1);
    T x;
  endclass
  c #(.N(2)) a;
endmodule
EOF
check missing 5 "missing value for parameter 'T' of class 'c'"

cat >many.sv <<EOF
module top;
  class c #(int N = 1);
  endclass
  c #(1, 2) a;
endmodule
EOF
check many 4 "too many parameters for class 'c' which has 1"

cat >name.sv <<EOF
module top;
  class c #(int N = 1);
  endclass
  c #(.M(2)) a;
endmodule
EOF
check name 4 "class 'c' does not have a parameter named 'M'"

cat >types.sv <<EOF
module top;
  class c #(int N = 1);
  endclass
  c #(1) a;
  c #(2) b;
  initial a = b;
endmodule
EOF
check types 6 "'c#(2)'"

cat >endless.sv <<EOF
module top;
  class c #(int N = 1);
    c #(N + 1) next;
  endclass
  c #(1) a;
endmodule
EOF
check endless 3 "needs an unlimited number of other classes"

cat >default.sv <<EOF
module top;
  class c #(int N = 1);
    c next;
  endclass
  c #(2) a;
  initial a.next = a;
endmodule
EOF
check default 3 "the name 'c' without parameters is the class with the default values"

cat >body.sv <<EOF
module top;
  class c #(int N = 1);
    extern function int f();
  endclass
  function int c #(1)::f();
    return N;
  endfunction
endmodule
EOF
check body 5 "must have the name of the class without parameters"

# The class is not in the same group of declarations
cat >later.sv <<EOF
typedef class c;
module top;
endmodule
class c #(int N = 1);
endclass
EOF
check later 1 "no declaration of class 'c' in this scope"
