-- User defined attributes of subprograms
package attr32_pkg is
    attribute at1 : integer;
    function g (x : integer) return integer;
    attribute at1 of g : function is 5;
    procedure q;
    attribute at1 of q [] : procedure is 6;
    impure function h return integer;
    attribute at1 of h : function is 7;
end package;
package body attr32_pkg is
    function g (x : integer) return integer is
    begin
        return x;
    end function;
    procedure q is
    begin
    end procedure;
    impure function h return integer is
    begin
        return 1;
    end function;
end package body;

entity attr32 is
    attribute at2 : integer;
end entity;

architecture test of attr32 is
    use work.attr32_pkg;

    function f1 (i : integer) return integer is
    begin
        return i;
    end function;
    attribute at2 of f1 : function is 3;

    function f2 return integer;
    attribute at2 of f2 [return integer] : function is 4;
    function f2 return integer is
    begin
        return 1;
    end function;

    procedure check (a, b : integer) is
    begin
        assert a = b severity failure;
    end procedure;
begin

    tst: process
    begin
        assert f1'at2 = 3 severity failure;
        assert f2'at2 = 4 severity failure;
        assert f2[return integer]'at2 = 4 severity failure;
        assert attr32_pkg.g'at1 = 5 severity failure;
        assert work.attr32_pkg.g'at1 = 5 severity failure;
        assert attr32_pkg.q'at1 = 6 severity failure;
        assert attr32_pkg.h'at1 = 7 severity failure;
        check(f2[return integer]'at2, 4);
        check(a => 3, b => f1[integer return integer]'at2);
        wait;
    end process;

end architecture;
