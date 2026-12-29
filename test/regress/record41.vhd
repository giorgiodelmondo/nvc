-- Record ports with elements which have no actual
package record41_pkg is
    type rec is record
        a, b : bit;
        c    : bit_vector(1 downto 0);
    end record;
end package;

use work.record41_pkg.all;

entity record41_sub is
    port ( r : in rec;
           d : in rec := ('0', '1', "10");
           o : out rec );
end entity;

architecture test of record41_sub is
begin
    o <= (r.b or r.a, d.b, d.c);

    process is
    begin
        wait for 1 ns;
        assert r = ('1', '0', "00");
        assert d = ('1', '1', "10");
        wait;
    end process;
end architecture;

-------------------------------------------------------------------------------

use work.record41_pkg.all;

entity record41 is
end entity;

architecture test of record41 is
    signal s : bit := '1';
    signal x, y : bit;
begin
    u : entity work.record41_sub
        port map ( r.a => s, d.a => s, o.a => y, o.b => x );

    process is
    begin
        wait for 1 ns;
        assert x = '1' and y = '1';
        wait;
    end process;
end architecture;
