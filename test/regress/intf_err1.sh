set -xe

cat >base.sv <<'EOF'
interface word #(parameter int W = 4);
  typedef logic [W-1:0] w_t;
  typedef struct { logic [W-1:0] a; string s; } r_t;
  typedef int arr_t [3];
  logic [W-1:0] v;
  r_t r;
endinterface
EOF
nvc -a base.sv

item () {
  cat >t.sv <<EOF
module top (word a);
  $1
endmodule
EOF
  nvc -a t.sv 2>err && exit 1
  cat err
  grep -F "t.sv:2" err
  grep -F -- "$2" err
}

item "typedef a.nope t; t x; initial x.y = 1;" "interface 'word' has no type named 'nope'"
[ $(grep -c "Error:" err) = 1 ]
item "typedef a.v t;" "interface 'word' has no type named 'v'"
item "typedef zz.w_t t;" "'zz' is not an instance of an interface or an interface port"
item "typedef a.v.w_t t;" "'v' is not an interface in interface 'word'"
item "if (1) begin word n(); typedef n.w_t t; end" "sorry, a type cannot be taken from an interface which is declared in a generate block"

run () {
  cat >t.sv <<EOF
module sub (word a, word b);
  $1
endmodule
module top;
  word #(4) x(); word #(5) y();
  sub $3 u(x, y);
endmodule
EOF
  nvc -a t.sv -e top 2>err && exit 1
  cat err
  grep -F -- "$2" err
}

run "initial a.r = b.r;" "the members of the structures have different sizes"
run "typedef b.r_t t; t z; initial a.r = z;" "the members of the structures have different sizes"
run "typedef a.arr_t t; t z;" "sorry, an unpacked array type cannot be taken from an interface"
run "typedef a.w_t t; t z;" "has no parameter 't'" "#(.t(int))"

# Through a virtual interface
cat >t.sv <<'EOF'
interface two;
  word w();
  typedef w.w_t t;
  t z;
endinterface
module top;
  two i(); virtual two v;
  initial begin v = i; v.z = 1; end
endmodule
EOF
nvc -a t.sv 2>err && exit 1
grep -F "as its type is taken from another interface" err

# The interface is not known when the module is analysed
cat >late.sv <<'EOF'
module sub (later a);
  typedef a.nope t;
endmodule
interface later;
endinterface
module top;
  later l();
  sub u(l);
endmodule
EOF
nvc -a late.sv -e top 2>err && exit 1
grep -F "interface 'later' has no type named 'nope'" err

cat >ok.sv <<'EOF'
module sub (word a, word b);
  typedef a.r_t t;
  t z;
  initial begin
    z = a.r;
    z.a = 3;
    a.r = z;
    #1 if (a.r.a !== 3) $fatal(1, "a");
    $display("PASSED");
  end
endmodule
module ok;
  word #(4) x(); word #(5) y();
  sub u(x, y);
endmodule
EOF
nvc -a base.sv ok.sv -e ok -r
