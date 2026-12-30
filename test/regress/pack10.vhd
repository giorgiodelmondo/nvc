-- Packages with bodies nested inside other units
package pack10_outer is
    package lp is
        constant k : integer := 3;
        constant deferred : integer;
        function f (x : integer) return integer;
        package deep is
            constant kk : integer;
            function g (x : integer) return integer;
        end package;
    end package;
    constant after_lp : integer := 7;
    function f (x : integer) return integer;
end package;

package body pack10_outer is
    package body lp is
        constant deferred : integer := integer'value("44");
        function f (x : integer) return integer is
        begin
            return x * k + deferred + deep.g(1);
        end function;
        package body deep is
            constant kk : integer := integer'value("5");
            function g (x : integer) return integer is
            begin
                return x + kk;
            end function;
        end package body;
    end package body;

    function f (x : integer) return integer is
    begin
        return lp.f(x) + 1;
    end function;
end package body;

-------------------------------------------------------------------------------

entity pack10_sub is
    generic ( n : integer );
    port ( o : out integer );
end entity;

architecture test of pack10_sub is
    package pp is
        constant size : integer := n * 2;
        type vec is array (1 to size) of integer;
        signal s : integer := n;
        function sum (v : vec) return integer;
        impure function get return integer;
        package inner is
            constant c : integer := size + 1;
        end package;
    end package;

    constant between : integer := 100;
    signal early : integer := pp.size;
    signal width : bit_vector(1 to pp.size);

    package body pp is
        function helper (x : integer) return integer is
        begin
            return x + between;
        end function;

        function sum (v : vec) return integer is
            variable r : integer := 0;
        begin
            for i in v'range loop
                r := r + v(i);
            end loop;
            return helper(r);
        end function;

        impure function get return integer is
        begin
            return s;
        end function;
    end package body;

    -- The same name as a function in the package
    function sum (x : integer) return integer is
    begin
        return x;
    end function;

    package consts is
        constant k : integer := n + 1;
        type e is (x, y);
    end package;
begin
    process is
        variable v : pp.vec := (others => 1);
        variable e : consts.e := consts.y;
        use consts.all;
        use pp.all;
    begin
        assert pp.size = n * 2;
        assert early = n * 2;
        assert width'length = n * 2;
        assert pp.inner.c = n * 2 + 1;
        assert v'length = n * 2;
        assert pp.sum(v) = n * 2 + 100;
        assert sum(4) = 4;
        assert get = n;
        s <= 50;
        wait for 1 ns;
        assert get = 50;
        assert consts.k = n + 1;
        assert e = consts.y;
        o <= pp.sum(v);
        wait;
    end process;
end architecture;

-------------------------------------------------------------------------------

entity pack10 is
end entity;

architecture test of pack10 is
    signal a, b : integer;
begin
    u1: entity work.pack10_sub generic map ( 2 ) port map ( a );
    u2: entity work.pack10_sub generic map ( 5 ) port map ( b );

    process is
        use work.pack10_outer.all;
    begin
        assert lp.k = 3;
        assert lp.deferred = 44;
        assert lp.deep.kk = 5;
        assert lp.deep.g(1) = 6;
        assert lp.f(4) = 62;
        assert f(4) = 63;
        assert after_lp = 7;
        wait for 2 ns;
        assert a = 104;
        assert b = 110;
        wait;
    end process;
end architecture;
