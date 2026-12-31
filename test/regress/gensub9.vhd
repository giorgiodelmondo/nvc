-- With --relaxed the predefined operator of the actual type is used for
-- the implicit "=" and "/=" of a generic type even when it is not visible
package gensub9_gen is
    generic ( type t );
    function same (l, r : t) return boolean;
end package;
package body gensub9_gen is
    function same (l, r : t) return boolean is
    begin
        return l = r;
    end function;
end package body;

package gensub9_types is
    type item_t is record
        a : integer;
        b : bit;
    end record;
end package;

entity gensub9 is
end entity;

architecture test of gensub9 is
    package p is new work.gensub9_gen
        generic map ( t => work.gensub9_types.item_t );
begin

    tst: process
        variable x, y : work.gensub9_types.item_t := (5, '1');
    begin
        assert p.same(x, y) severity failure;
        y.a := 6;
        assert not p.same(x, y) severity failure;
        wait;
    end process;

end architecture;
