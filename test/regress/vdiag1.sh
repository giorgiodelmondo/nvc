set -xe

# Errors in the source must give a message and not stop the compiler

try() {
  if nvc -a $1 -e $2 > out 2>&1 && [ $# = 2 ]; then cat out; exit 1; fi
  cat out
  if grep "Caught\|cannot handle\|Assertion\|missing variable" out; then
    exit 1
  fi
}

# An argument cannot be used in the default value of another one

cat > t1.sv <<'END'
module t1;
   function automatic int f(int a, int b = a * 2); return b; endfunction
   initial $display("%0d", f(3));
endmodule
END

try t1.sv t1
grep "'a' cannot be used in the default value" out

# Variable of a named block

cat > t2.sv <<'END'
module t2;
   initial begin : b
      int x;
      x = 1;
      $display("%0d", b.x);
   end
endmodule
END

try t2.sv t2
grep "sorry, cannot reference 'x' in 'b'" out

cat > t3.sv <<'END'
module t3;
   timeunit 1ns; timeprecision timeprecision 1ps;
endmodule
END

try t3.sv t3

cat > t4.sv <<'END'
module t4;
   bit clk, b;
   default clocking cb @(posedge posedge clk); endclocking
   a1: assert property ($rose(b) |-> b);
endmodule
END

# The second edge is not reported
try t4.sv t4 any

cat > t5.sv <<'END'
package p;
   class A; function )(int i); endfunction endclass
   class B extends A; int s;
      function new(int s, int i = 5); super.new(i); endfunction
   endclass
endpackage
module t5; endmodule
END

try t5.sv t5

cat > t6.sv <<'END'
module t6;
   class A; virtual function void p(ref string o); endfunction endclass
   class B extends A;
      virtual function void p(ref string o); super.p.o); endfunction
   endclass
   B b;
   initial begin b = new; $display("%0d", b.p(p()); $display("x"); end
endmodule
END

try t6.sv t6

cat > t7.vhd <<'END'
entity t7 is end entity;
architecture a of t7 is
   type m is array (natural range <>, natural range <>) of integer;
   constant mm : m(0 to 1, 2 downto 0 0) := ((1, 2, 3), (4, 5, 6));
begin
   process begin
      assert mm(1, 2) = 4 and mm'length(2) = 3;
      wait;
   end process;
end architecture;
END

try t7.vhd t7
