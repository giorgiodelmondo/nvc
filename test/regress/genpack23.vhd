-- Library package with a generic map
package genpack23_pack is
    generic ( c : natural; s : string; t : bit_vector(1 to 2) := "10" );
    generic map ( c => 5, s => "hello" );

    constant k : natural := c + 1;
    function get return natural;
    function get return string;
    function get return bit_vector;
end package;

package body genpack23_pack is
    constant n : natural := k + c;

    function get return natural is
    begin
        return c + n;
    end function;

    function get return string is
    begin
        return s;
    end function;

    function get return bit_vector is
    begin
        return t;
    end function;
end package body;

entity genpack23 is
end entity;

architecture test of genpack23 is
begin
    process is
        variable i : natural;
    begin
        i := work.genpack23_pack.get;
        assert i = 16 severity failure;
        assert string'(work.genpack23_pack.get) = "hello" severity failure;
        assert bit_vector'(work.genpack23_pack.get) = "10" severity failure;
        assert work.genpack23_pack.k = 6 severity failure;
        wait;
    end process;
end architecture;
