-- A port whose name is also a visible type: "rec(0) =>" is an indexed
-- formal, not a type conversion (lvdsim issue 9)
package formal_clash1_pack is
    type rec is record
        a : bit;
        b : bit;
    end record;
    type rec_vec is array (natural range <>) of rec;
end package;

use work.formal_clash1_pack.all;

entity formal_clash1_sub is
    port ( rec : out rec_vec(0 downto 0);
           i   : in  bit_vector(1 downto 0) );
end entity;

architecture test of formal_clash1_sub is
begin
    rec(0).a <= i(0);
    rec(0).b <= i(1);
end architecture;

use work.formal_clash1_pack.all;

entity formal_clash1 is
end entity;

architecture test of formal_clash1 is
    signal s1 : rec_vec(1 downto 0);
    signal s2 : rec_vec(0 downto 0);
    signal v  : bit_vector(1 downto 0) := "10";
begin

    -- Indexed formal
    u1 : entity work.formal_clash1_sub
        port map ( rec(0) => s1(0), i => v );

    -- Indexed and selected formals
    u2 : entity work.formal_clash1_sub
        port map ( rec(0).a => s2(0).a, rec(0).b => s2(0).b,
                   i(0) => v(1), i(1) => v(0) );

    -- Positional actual starting with a type mark: still a conversion
    u3 : entity work.formal_clash1_sub
        port map ( open, bit_vector(v) );

    check: process is
    begin
        wait for 1 ns;
        assert s1(0) = ('0', '1');
        assert s2(0) = ('1', '0');
        wait;
    end process;

end architecture;
