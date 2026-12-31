-- Call the methods of a protected type through an external name
package ename21_pkg is
    type counter_t is protected
        procedure inc (n : natural := 1);
        impure function get return natural;
    end protected;
end package;
package body ename21_pkg is
    type counter_t is protected body
        variable count : natural := 0;
        procedure inc (n : natural := 1) is
        begin
            count := count + n;
        end procedure;
        impure function get return natural is
        begin
            return count;
        end function;
    end protected body;
end package body;

entity ename21_sub is
end entity;
architecture test of ename21_sub is
    shared variable sv : work.ename21_pkg.counter_t;
begin
    p1: process
    begin
        sv.inc(3);
        wait for 2 ns;
        assert sv.get = 8 severity failure;
        wait;
    end process;
end architecture;

entity ename21 is
end entity;
architecture test of ename21 is
begin
    u: entity work.ename21_sub;

    tst: process
        use work.ename21_pkg.all;
    begin
        wait for 1 ns;
        assert <<variable u.sv : counter_t>>.get = 3 severity failure;
        <<variable u.sv : counter_t>>.inc;
        <<variable u.sv : counter_t>>.inc(4);
        assert <<variable u.sv : counter_t>>.get = 8 severity failure;
        wait;
    end process;
end architecture;
