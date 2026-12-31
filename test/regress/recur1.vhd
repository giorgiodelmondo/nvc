package recur1_pack is
    type t is range 0 to 3;
    function f (a, b : t) return t;
    function "=" (a, b : t) return boolean;
end package;

package body recur1_pack is
    function f (a, b : t) return t is
    begin
        return a + b;
    end function;

    function "=" (a, b : t) return boolean is
    begin
        return a = b;               -- Calls itself
    end function;
end package body;

-------------------------------------------------------------------------------

entity recur1 is
end entity;

use work.recur1_pack.all;

architecture test of recur1 is
    signal enable : boolean := false;

    function fact (n : natural) return natural is
    begin
        if n = 0 then
            return 0;
        else
            return (fact(n - 1) + n) mod 1000;
        end if;
    end function;
begin
    process is
    begin
        assert fact(2000) = 0 severity failure;
        if enable then
            assert f(1, 2) = 0;     -- Must not crash the compiler
        end if;
        wait;
    end process;
end architecture;
