-- Instances of generic packages inside other generic packages
package genpack22_leaf is
    generic ( last : positive := 10; name : string := "none" );
    subtype index is natural range 0 to last;
    function get_last return natural;
    function get_name return string;
end package;

package body genpack22_leaf is
    function get_last return natural is
    begin
        return last;
    end function;

    function get_name return string is
    begin
        return name;
    end function;
end package body;

package genpack22_mid is
    generic ( size : positive := 3 );
    package inner is new work.genpack22_leaf
        generic map ( last => size, name => integer'image(size) );
end package;

package genpack22_outer is
    generic ( size : positive := 3 );
    package mid is new work.genpack22_mid generic map ( size => size + 1 );
end package;

package genpack22_top is new work.genpack22_mid generic map ( size => 4 );

package genpack22_plain is
    package inner is new work.genpack22_leaf generic map ( last => 7 );
end package;

entity genpack22 is
end entity;

architecture test of genpack22 is
    package deep is new work.genpack22_outer generic map ( size => 15 );
    signal s : natural := 0;
begin
    process is
        type t_mem is array (work.genpack22_top.inner.index) of bit;
        variable m : t_mem;
    begin
        assert work.genpack22_top.inner.index'high = 4 severity failure;
        assert deep.mid.inner.index'high = 16 severity failure;
        assert work.genpack22_plain.inner.index'high = 7 severity failure;
        assert m'length = 5 severity failure;
        assert work.genpack22_top.inner.get_last = 4 severity failure;
        assert deep.mid.inner.get_last = 16 severity failure;
        assert work.genpack22_top.inner.get_name = "4" severity failure;
        assert deep.mid.inner.get_name = "16" severity failure;
        assert work.genpack22_plain.inner.get_name = "none" severity failure;
        wait;
    end process;
end architecture;
