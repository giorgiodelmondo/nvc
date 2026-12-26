set -xe

# Errors found when the type parameters of a module have their values

cat >bad1.sv <<'END'
module sub1 #(parameter type T = logic) (input T a);
  wire x;
  assign x = a.nope;
endmodule

module bad1;
  typedef struct packed { logic q; logic r; } st_t;
  st_t s;
  sub1 #(.T(st_t)) u (s);
endmodule
END

cat >bad2.sv <<'END'
module sub2 #(parameter type T) (input T a);
endmodule

module bad2;
  logic a;
  sub2 u (a);
endmodule
END

cat >bad3.sv <<'END'
module sub3 #(parameter type T = logic, parameter int N = 1) (input T a);
endmodule

module bad3;
  logic a;
  sub3 #(.T(5)) u1 (a);
  sub3 #(.N(logic [1:0])) u2 (a);
  sub3 #(.Z(logic)) u3 (a);
  sub3 #(logic, 1, 2) u4 (a);
endmodule
END

cat >bad4.sv <<'END'
module sub4 #(parameter type T = logic) (input logic a);
  T [1:0] x;
endmodule

module bad4;
  logic a;
  sub4 #(.T(real)) u (a);
endmodule
END

for i in 1 2 3 4; do
  nvc -a bad$i.sv
  ! nvc -e bad$i 2>err$i.txt
  cat err$i.txt
done

grep "struct has no field named 'nope'" err1.txt
grep "while elaborating this instance of 'sub1'" err1.txt
grep "missing value for parameter 'T'" err2.txt
grep "the value of parameter 'T' must be a data type" err3.txt
grep "the value of parameter 'N' cannot be a data type" err3.txt
grep "has no parameter 'Z'" err3.txt
grep "has 2 parameters but 3 values given" err3.txt
grep "packed dimensions cannot be used with this type" err4.txt

# The defaults are used for an instance in VHDL

cat >vl.sv <<'END'
module vl #(parameter type T = logic [3:0], parameter int N = 3)
           (input T a, output T y);
  T t;
  assign t = a + T'(N);
  assign y = t;
endmodule
END

cat >top.vhd <<'END'
library ieee;
use ieee.std_logic_1164.all;

entity top is
end entity;

architecture test of top is
    component vl is
        generic ( N : integer );
        port ( a : in std_logic_vector(3 downto 0);
               y : out std_logic_vector(3 downto 0) );
    end component;
    signal a, y : std_logic_vector(3 downto 0);
begin
    u : component vl generic map ( N => 5 ) port map ( a, y );

    process is
    begin
        a <= "0010";
        wait for 1 ns;
        assert y = "0111" report "wrong result" severity failure;
        report "mixed ok";
        wait;
    end process;
end architecture;
END

nvc -a vl.sv top.vhd -e top -r top 2>mixed.txt || { cat mixed.txt; exit 1; }
grep "mixed ok" mixed.txt
