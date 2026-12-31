-- The bounds of an unconstrained port which is associated with a
-- conversion function
package conv24_pack is
    subtype t_small is bit_vector(4 downto 0);
    type t_int_vec is array (natural range <>) of integer;
    subtype t_wide is t_int_vec(1 to 8);
    function widen (x : t_small) return t_wide;
    function narrow (x : t_wide) return t_small;
end package;

package body conv24_pack is
    function widen (x : t_small) return t_wide is
        variable r : t_wide := (others => 7);
    begin
        for i in x'range loop
            r(i + 1) := bit'pos(x(i));
        end loop;
        return r;
    end function;

    function narrow (x : t_wide) return t_small is
        variable r : t_small;
    begin
        for i in r'range loop
            if x(i + 1) = 1 then
                r(i) := '1';
            end if;
        end loop;
        return r;
    end function;
end package body;

-------------------------------------------------------------------------------

use work.conv24_pack.all;

entity conv24_sub is
    port ( i : in t_int_vec;
           o : out t_int_vec );
end entity;

architecture test of conv24_sub is
begin
    assert i'left = 1 and i'right = 8 severity failure;
    assert o'left = 1 and o'right = 8 severity failure;

    o <= i;
end architecture;

-------------------------------------------------------------------------------

use work.conv24_pack.all;

entity conv24 is
end entity;

architecture test of conv24 is
    signal s, r : t_small := "11010";
begin
    u : entity work.conv24_sub
        port map ( i => widen(s), narrow(o) => r );

    process is
    begin
        wait for 1 ns;
        assert r = "11010" severity failure;
        s <= "00111";
        wait for 1 ns;
        assert r = "00111" severity failure;
        wait;
    end process;
end architecture;
