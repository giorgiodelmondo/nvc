-- Procedures without parameters inside a subprogram with parameters, in an
-- instantiated package, must stay different
package gensub8_pkg is
    generic ( g : integer := 0 );
    procedure run (n : integer; r : out integer);
    function fn (n : integer) return integer;
end package;

package body gensub8_pkg is
    procedure run (n : integer; r : out integer) is
        variable seen, trace : integer := 0;

        procedure first is
        begin
            seen := 1;
        end procedure;

        procedure second is
            procedure inner is
            begin
                seen := 2;
            end procedure;
        begin
            inner;
        end procedure;

        procedure third is
            procedure inner is
            begin
                seen := 3 + g;
            end procedure;
        begin
            inner;
        end procedure;
    begin
        first;
        trace := trace * 10 + seen;
        second;
        trace := trace * 10 + seen;
        third;
        trace := trace * 10 + seen;
        r := trace;
    end procedure;

    function fn (n : integer) return integer is
        variable x : integer := n;

        procedure add is
        begin
            x := x + 1;
        end procedure;

        procedure double is
        begin
            x := x * 2;
        end procedure;
    begin
        add;
        double;
        return x;
    end function;
end package body;

-------------------------------------------------------------------------------

entity gensub8 is
end entity;

architecture test of gensub8 is
    package p1 is new work.gensub8_pkg generic map (g => 1);
    package p5 is new work.gensub8_pkg generic map (g => 5);
begin
    process is
        variable r : integer;
    begin
        p1.run(0, r);
        assert r = 124 report integer'image(r);
        p5.run(0, r);
        assert r = 128 report integer'image(r);
        assert p1.fn(3) = 8;
        wait;
    end process;
end architecture;
