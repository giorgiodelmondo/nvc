set -xe

# Classes with parameters from a package in a library

cat >pack0.sv <<EOF
package pack0;
  typedef struct packed { logic [3:0] a; logic [3:0] b; } rec_t;
  localparam int K = 7;
  function automatic int twice(int x); return 2 * x; endfunction
endpackage
EOF

cat >pack.sv <<EOF
package pack;
  import pack0::*;
  typedef class bar;
  class foo #(type T = int);
    static int made = 0;
    bar #(T) other;
    T item;
    function new(); made++; endfunction
    extern function int total(int add);
  endclass
  class bar #(type T = int);
    static int made = 0;
    foo #(T) owner;
    function new(foo #(T) f); owner = f; made += twice(K); endfunction
  endclass
  function int foo::total(int add); return made + add + K; endfunction
  class conf #(int W = 8, string NAME = "none", real R = 1.5,
               logic [W-1:0] RESET = '1);
    logic [W-1:0] q = RESET;
    function string show();
      return \$sformatf("%s %0d %h %0.2f", NAME, W, q, R);
    endfunction
  endclass
  class single #(type T = int);
    local static single #(T) inst;
    T value;
    static function single #(T) get();
      if (inst == null) inst = new;
      return inst;
    endfunction
  endclass
  typedef conf #(5, "five") five_t;
endpackage
EOF

cat >top.sv <<EOF
class counter #(int S = 1);
  static int n = 0;
  static function int next(); n += S; return n; endfunction
endclass
import pack::*;
module m1;
  foo #(pack0::rec_t) f;
  bar #(pack0::rec_t) b;
  conf #(12, "abc", 2.25) r;
  single #(int) s;
  initial begin
    f = new; b = new(f); f.other = b; f.item = 8'h5a; r = new;
    \$display("%0d %0d %h %s", foo #(pack0::rec_t)::made,
             bar #(pack0::rec_t)::made, b.owner.item.a, r.show());
    s = single #(int)::get();
    s.value = 42;
    void'(counter #(3)::next());
  end
endmodule
module m2 #(parameter int P = 4);
  typedef struct { int x; } local_t;
  foo #(pack0::rec_t) f;
  foo #(local_t) l;
  bar #(pack0::rec_t) b;
  conf #(P) r1;
  conf #(5, "five") r2;
  five_t r3;
  single #(int) s;
  initial begin
    #(P) f = new; l = new; l.item.x = 9; r1 = new; r3 = new; r2 = r3;
    \$display("%0d %0d %0d", f.total(100), l.total(0), l.item.x);
    \$display("%s, %s", r1.show(), r2.show());
    s = single #(int)::get();
    \$display("%0d %0d", s.value, counter #(3)::next());
  end
endmodule
module top;
  m1 a();
  m2 #(6) b();
  m2 #(9) c();
endmodule
EOF

cat >expect <<EOF
1 14 5 abc 12 fff 2.25
109 8 9
none 6 3f 1.50, five 5 1f 1.50
42 6
110 8 9
none 9 1ff 1.50, five 5 1f 1.50
42 9
EOF

# Each in its own command
nvc -a pack0.sv
nvc -a pack.sv
nvc -a top.sv
nvc -e top
nvc -r top | tee out1
diff -u expect out1

# All together
nvc --work=work2 -a pack0.sv pack.sv top.sv -e top -r | tee out2
diff -u expect out2

nvc --work=work3 -a --single-unit pack0.sv pack.sv top.sv -e top -r | tee out3
diff -u expect out3

# The package is changed and analysed again
sed 's/made + add + K/made + add + K + 1000/' pack.sv >pack_new.sv
nvc -a pack_new.sv
nvc -a top.sv -e top -r | tee out4
sed -e 's/^109 8/1109 1008/' -e 's/^110 8/1110 1008/' expect >expect4
diff -u expect4 out4
