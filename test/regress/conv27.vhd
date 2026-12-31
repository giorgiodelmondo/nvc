-- Unconstrained record ports associated with type conversions
package conv27_pack is
    type rec is record
        a : integer;
        v : bit_vector;
    end record;
    type vec2d is array (natural range <>) of bit_vector;
end package;

use work.conv27_pack.all;

entity conv27_sub is
    port ( i1, i2, i3 : in rec;
           i4 : in vec2d;
           o1, o2 : out rec;
           o3 : out vec2d );
end entity;

architecture test of conv27_sub is
begin
    process is
    begin
        o1 <= (2, "011");
        o2 <= (3, "111");
        o3 <= ("011", "001");
        wait for 1 ns;
        assert i1 = (1, "101") and i2 = (1, "101") severity failure;
        assert i3 = (5, "001") severity failure;
        assert i4 = ("101", "111") severity failure;
        wait for 1 ns;
        assert i1 = (4, "100") and i2 = (4, "100") severity failure;
        o1 <= (6, "000");
        wait;
    end process;
end architecture;

use work.conv27_pack.all;

entity conv27 is
end entity;

architecture test of conv27 is
    subtype srec is rec(v(2 downto 0));
    subtype svec is vec2d(0 to 1)(1 to 3);

    function ident (r : rec) return srec is
    begin
        return r;
    end function;

    signal r, q1, q2 : srec := (1, "101");
    signal b, q3 : svec := ("101", "111");
begin
    u : entity work.conv27_sub
        port map ( i1 => srec(r), i2 => ident(r), i3 => srec'(5, "001"),
                   i4 => svec(b), srec(o1) => q1, o2 => q2, svec(o3) => q3 );

    process is
    begin
        wait for 1 ns;
        assert q1 = (2, "011") and q2 = (3, "111") severity failure;
        assert q3 = ("011", "001") severity failure;
        r <= (4, "100");
        wait for 2 ns;
        assert q1 = (6, "000") severity failure;
        wait;
    end process;
end architecture;
