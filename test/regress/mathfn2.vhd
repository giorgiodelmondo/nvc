library ieee;
use ieee.math_real.all;
use ieee.std_logic_1164.all;

entity mathfn2 is
end entity;

architecture test of mathfn2 is
    signal half : real := 0.5;          -- Not known when compiling

    procedure check (name : string; got, expect : real) is
    begin
        assert abs(got - expect) < 1.0e-9
            report name & " got " & real'image(got) & " expected "
            & real'image(expect);
    end procedure;
begin

    p1: process is
        variable x       : real;
        variable v, w, r : std_logic_vector(36 downto 0);
        variable e       : std_logic_vector(36 downto 0);
    begin
        -- Enough times that the code is optimised
        for k in 1 to 300 loop
            x := half;
            check("tan", tan(x), 0.5463024898437905);
            check("arcsin", arcsin(x), 0.5235987755982989);
            check("arccos", arccos(x), 1.0471975511965979);
            check("arctan 1", arctan(x, -1.0), 2.677945044588987);
            check("arctan 2", arctan(-x, -1.0), -2.677945044588987);
            check("sinh", sinh(x), 0.5210953054937474);
            check("cosh", cosh(x), 1.1276259652063807);
            check("tanh", tanh(x), 0.46211715726000973);
            check("arcsinh", arcsinh(x), 0.48121182505960347);
            check("arccosh", arccosh(x + 1.0), 0.9624236501192069);
            check("arctanh", arctanh(x), 0.5493061443340549);
            check("log10", log10(x), -0.3010299956639812);
            check("log2", log2(x), -1.0);
            check("log", log(x, 4.0), -0.5);
            check("cbrt", cbrt(x), 0.7937005259840998);
            check("real ** real", x ** 2.5, 0.1767766952966369);
            check("integer ** real", 2 ** x, 1.4142135623730951);
            check("round", round(-5.0 * x), -3.0);
            check("ceil", ceil(-5.0 * x), -2.0);

            for i in v'range loop
                v(i) := std_ulogic'val((i * 7 + k) mod 9);
                w(i) := std_ulogic'val((i * 5 + k / 9) mod 9);
            end loop;

            r := v and w;
            for i in r'range loop
                e(i) := v(i) and w(i);
            end loop;
            assert r = e report "and";
            r := v or w;
            for i in r'range loop
                e(i) := v(i) or w(i);
            end loop;
            assert r = e report "or";
            r := v xor w;
            for i in r'range loop
                e(i) := v(i) xor w(i);
            end loop;
            assert r = e report "xor";
            r := not v;
            for i in r'range loop
                e(i) := not v(i);
            end loop;
            assert r = e report "not";
            r := to_x01(v);
            for i in r'range loop
                e(i) := to_x01(v(i));
            end loop;
            assert r = e report "to_x01";

            wait for 1 ns;
        end loop;
        wait;
    end process;

end architecture;
