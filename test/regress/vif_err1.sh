set -xe

cat >base.sv <<'EOF'
interface bus #(W = 8);
  logic [W-1:0] d;
  logic c, e;
  modport mp(input d, output c);
endinterface
interface oth;
  logic [7:0] d;
endinterface
EOF
nvc -a base.sv

# Statement with an error or a warning
check () {
  cat >t.sv <<EOF
module top;
  bus b(); bus #(4) b4(); oth o(); bus ba[2]();
  virtual bus v, arr[2], q[\$]; virtual bus.mp m; virtual bus #(4) v4;
  class K; endclass
  K k; int i;
  function void f(virtual bus.mp x); endfunction
  initial begin
    v = b; m = b; m = b.mp; v4 = b4; k = new;

    $1
  end
endmodule
EOF
  nvc -a t.sv 2>err || true
  cat err
  grep -F "t.sv:10" err
  grep -F -- "$2" err
}

item () {
  cat >t.sv <<EOF
module top;
  bus b(); virtual bus v; logic [7:0] w;
  $1
endmodule
EOF
  ! nvc -a t.sv 2>err
  cat err
  grep -F "t.sv:3" err
  grep -F -- "$2" err
}

elab () {
  cat >t.sv <<EOF
module sub;
  logic x;
endmodule
module top;
  sub s(); bus #(4) b4(); oth o(); virtual bus v;
  initial v = $1;
endmodule
EOF
  nvc -a t.sv
  ! nvc -e top 2>err
  cat err
  grep -F "t.sv:6" err
  grep -F -- "$2" err
}

check "v = o;" "interface 'oth' is not compatible with virtual interface 'bus'"
check "v = v4;" "parameter 'W' of interface 'bus' is different"
check "v = k;" "an object of class 'K' is not compatible with a virtual interface"
check "v = 5;" "is not compatible with 'virtual interface'"
check "i = v;" "value of type 'virtual interface' is not compatible with"
check "b = v;" "'b' is an instance and cannot be the target of an assignment"
check "m.d = 1;" "'d' cannot be assigned as it is an input of modport 'mp'"
check "m.e = 1;" "'e' cannot be used here as it is not in modport 'mp' of interface 'bus'"
check "v.zz = 1;" "interface 'bus' has no member named 'zz'"
check "v = m;" "a virtual interface with modport 'mp' is used as one without a modport"
check "i = v + 1;" "invalid operands for binary expression"
check "if (v == v4) i = 1;" "parameter 'W' of interface 'bus' is different"
check "q.push_back(o);" "interface 'oth' is not compatible with virtual interface 'bus'"
check "f(v4);" "parameter 'W' of interface 'bus' is different"
check "\$cast(v, v4);" "cast is not supported with a virtual interface"
check "arr = ba;" "sorry, an array of instances cannot be assigned as a whole"

item "assign v.d = 1;" "'d' cannot be used in a continuous assignment"
item "assign w = v.d;" "'d' cannot be used in a continuous assignment"
item "virtual nope x;" "interface 'nope' not found"
item "virtual bus.zz x;" "'zz' is not a modport of interface 'bus'"
item "union { virtual bus a; int c; } u;" "a union cannot be a virtual interface"

elab "b4" "parameter 'W' of interface 'bus' has another value"
elab "top.s" "'s' is not an instance of an interface"
elab "top.o" "instance 'o' of interface 'oth' is not compatible"
elab "top.s.x" "'x' is not compatible with virtual interface"

cat >t.sv <<EOF
interface other;
  virtual bus v;
endinterface
EOF
! nvc -a t.sv 2>err
cat err
grep "virtual interface 'v' cannot be declared in an interface" err
