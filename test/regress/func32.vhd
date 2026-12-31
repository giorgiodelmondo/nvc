-- Default value of a parameter which is not a static expression
package func32_pack is
    function since (t : time := now) return time;
    function add (x : integer; t : time := now; y : integer := 1) return integer;
end package;

package body func32_pack is
    function since (t : time := now) return time is
    begin
        return t;
    end function;

    function add (x : integer; t : time := now; y : integer := 1)
        return integer is
    begin
        return x + y + t / ns;
    end function;
end package body;

use work.func32_pack.all;

entity func32 is
end entity;

architecture test of func32 is
begin
    process is
    begin
        wait for 5 ns;
        assert since = 5 ns severity failure;
        assert add(1) = 7 severity failure;
        assert add(1, y => 5) = 11 severity failure;
        assert add(1, 2 ns) = 4 severity failure;
        wait for 1 ns;
        assert since = 6 ns severity failure;
        assert add(1) = 8 severity failure;
        wait;
    end process;
end architecture;
