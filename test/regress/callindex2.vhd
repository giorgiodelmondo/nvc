-- Functions with a default argument where one of them returns an array: the
-- result of the call itself is preferred to an element of the result of a
-- call without arguments

package callindex2_pack is
    type level_t is (low, mid, high);
    type count_t is array (level_t) of integer;
    type list_t is array (natural range <>) of integer;
    type rec_t is record
        a, b : integer;
    end record;

    impure function total (id : integer := 0) return count_t;
    impure function total (id : integer := 0) return integer;
    impure function items (id : integer := 0) return list_t;
    impure function items (id : integer := 0) return integer;
    impure function items (id : integer := 0) return rec_t;
end package;

package body callindex2_pack is
    impure function total (id : integer := 0) return count_t is
    begin
        return (id, id + 1, id + 2);
    end function;

    impure function total (id : integer := 0) return integer is
    begin
        return 100 + id;
    end function;

    impure function items (id : integer := 0) return list_t is
    begin
        return (20, 21, 22, id);
    end function;

    impure function items (id : integer := 0) return integer is
    begin
        return 200 + id;
    end function;

    impure function items (id : integer := 0) return rec_t is
    begin
        return (300 + id, 400 + id);
    end function;
end package body;

-------------------------------------------------------------------------------

entity callindex2 is
end entity;

use work.callindex2_pack.all;

architecture test of callindex2 is
    type pt is protected
        impure function get (i : integer) return integer;
        impure function get return integer;
    end protected;

    type pt is protected body
        impure function get (i : integer) return integer is
        begin
            return i + 1;
        end function;

        impure function get return integer is
        begin
            return 50;
        end function;
    end protected body;

    shared variable p : pt;

    impure function sum (i : integer) return integer is
    begin
        return total(p.get(i));
    end function;

    impure function sum (i : integer) return count_t is
    begin
        return total(p.get(i));
    end function;
begin

    process is
        variable v : integer;
        variable c : count_t;
        variable l : list_t(0 to 3);
        variable r : rec_t;
    begin
        v := sum(2);
        assert v = 103 severity failure;
        c := sum(2);
        assert c = (3, 4, 5) severity failure;
        v := total(p.get);
        assert v = 150 severity failure;
        v := total(high);               -- Element of the result
        assert v = 2 severity failure;
        v := total(5)(mid);
        assert v = 6 severity failure;
        v := total(5) + items(1);
        assert v = 306 severity failure;
        v := items(p.get(1));
        assert v = 202 severity failure;
        l := items(7);
        assert l = (20, 21, 22, 7) severity failure;
        v := items(7)(3);
        assert v = 7 severity failure;
        r := items(p.get(1));
        assert r = (302, 402) severity failure;
        v := items(2).b;
        assert v = 402 severity failure;
        wait;
    end process;

end architecture;
