-- The initial value of S'DELAYED is the initial value of the prefix also
-- when S is a port
package delay7_pkg is
    type rec is record
        a : bit;
        b : bit_vector(1 to 2);
        c : natural;
        d : real;
    end record;
    function inv (b : bit) return bit;
end package;
package body delay7_pkg is
    function inv (b : bit) return bit is
    begin
        return not b;
    end function;
end package body;

use work.delay7_pkg.all;
entity delay7_sub is
    port ( p, i : in bit; v : in bit_vector(0 to 1); r : in rec );
end entity;
architecture test of delay7_sub is
begin

    tst: process
    begin
        assert p = '1' and p'delayed = '1' and p'delayed(1 ns) = '1'
            severity failure;
        assert i = '1' and i'delayed = '1' and i'delayed(1 ns) = '1'
            severity failure;
        assert v = "11" and v'delayed = "11" and v'delayed(1 ns) = "11"
            severity failure;
        assert r'delayed(1 ns) = ('1', "10", 5, 1.5) severity failure;
        assert not p'delayed'event severity failure;
        assert p'delayed(1 ns)'last_value = '1' severity failure;
        assert p'delayed(1 ns)'last_event = time'high severity failure;
        wait for 2 ns;
        assert p'delayed(1 ns)'last_event = time'high severity failure;
        wait until p = '0';
        assert now = 5 ns and p'delayed(1 ns) = '1' severity failure;
        assert r'delayed(1 ns).c = 5 severity failure;
        wait until p'delayed(1 ns) = '0' for 10 ns;
        assert now = 6 ns severity failure;
        assert r'delayed(1 ns) = ('1', "01", 7, 2.5) severity failure;
        wait;
    end process;

    noevent: process (p'delayed, i'delayed(1 ns), v'delayed) is
    begin
        assert now = 0 ns or now = 5 ns severity failure;
    end process;

end architecture;

use work.delay7_pkg.all;
entity delay7 is
end entity;
architecture test of delay7 is
    signal s : bit := '1';
    signal z : bit := '0';
    signal v : bit_vector(0 to 1) := "11";
    signal r : rec := ('1', "10", 5, 1.5);
begin

    u: entity work.delay7_sub
        port map ( p => s, i => inv(z), v => v, r => r );

    s <= '0' after 5 ns;
    r <= ('1', "01", 7, 2.5) after 5 ns;

end architecture;
