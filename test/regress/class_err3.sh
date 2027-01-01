set -xe

check () {
  ! nvc -a $1.sv 2>err
  grep -E "$1.sv:$2\$" err
  grep "sorry, method 'randomize' of an object is not supported" err
}

cat >member.sv <<EOF
class base;
  int a;
  rand int n;
endclass
class derived extends base;
endclass
module top;
  derived d = new;
  initial \$display("%d", d.randomize());
endmodule
EOF
check member 9

cat >inside.sv <<EOF
class base;
  function int go;
    return randomize();
  endfunction
  constraint c { 1 > 0; }
endclass
EOF
check inside 3

# An object of the derived class can be in the variable
cat >virtual.sv <<EOF
class base;
endclass
module top;
  function int go(base b);
    return b.randomize();
  endfunction
  class derived extends base;
    randc bit [3:0] n;
  endclass
endmodule
EOF
check virtual 8

cat >later.sv <<EOF
class base;
  function int go;
    return randomize();
  endfunction
endclass
class derived extends base;
  rand int n;
endclass
EOF
check later 7

cat >before.sv <<EOF
class base;
  int n;
  function void pre_randomize;
    n = 1;
  endfunction
endclass
module top;
  base b = new;
  initial \$display("%d", b.randomize());
endmodule
EOF
check before 9

cat >args.sv <<EOF
class base;
  int n;
endclass
module top;
  base b = new;
  initial begin
    if (b.randomize(n))
      \$display("1");
    if (b.randomize() with { n > 1; })
      \$display("2");
  end
endmodule
EOF
check args 7
check args 9
