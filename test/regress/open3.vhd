entity open3 is end entity;
architecture test of open3 is
    function f (a : integer := 5; b : integer := 7) return integer is
    begin
        return a * 10 + b;
    end function;
    procedure p (a : integer := 5; b : integer := 7; r : out integer) is
    begin
        r := a * 10 + b;
    end procedure;
begin
    process is
        variable r : integer;
    begin
        assert f(a => open) = 57 severity failure;
        assert f(open, 1) = 51 severity failure;
        assert f(b => open, a => 2) = 27 severity failure;
        p(open, 1, r);
        assert r = 51;
        p(b => open, a => 2, r => r);
        assert r = 27;
        wait;
    end process;
end architecture;
