-- Expanded names of overloaded functions without arguments
package alias16_pack is
    function name return string;
    function name return integer;
    function name return boolean;
    function other (x : integer) return integer;
    function other (x : boolean) return integer;
end package;

package body alias16_pack is
    function name return string is
    begin
        return "abc";
    end function;

    function name return integer is
    begin
        return 42;
    end function;

    function name return boolean is
    begin
        return true;
    end function;

    function other (x : integer) return integer is
    begin
        return x + 1;
    end function;

    function other (x : boolean) return integer is
    begin
        return 7;
    end function;
end package body;

-------------------------------------------------------------------------------

entity alias16 is
end entity;

architecture test of alias16 is
    signal s : integer := work.alias16_pack.name;
begin

    p1: process is
        variable i : integer;
        constant c : string := work.alias16_pack.name;
    begin
        assert s = 42;
        assert c = "abc";
        i := work.alias16_pack.name;
        assert i = 42;
        assert work.alias16_pack.name;
        assert i = work.alias16_pack.name;
        assert work.alias16_pack.other(work.alias16_pack.name + 1) = 44;
        assert work.alias16_pack.other(false) = 7;
        wait;
    end process;

end architecture;
