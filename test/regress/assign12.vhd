entity assign12 is
end entity;
architecture test of assign12 is
    type arr is array (natural range <>) of bit_vector;
    signal d : arr(2 downto 0)(1 to 4) := (X"1", X"2", X"3");
    signal i : bit_vector(1 to 4) := X"4";
    signal o : bit_vector(1 to 4);
    signal clk : bit;
    procedure split (variable v : in arr; variable h : out bit_vector) is
        variable t : arr(1 to v'length - 1)(v'element'range);
    begin
        (h, t) := v;
        assert t(1) = v(v'left + 1) severity failure;
    end procedure;
begin
    (o, d) <= d & i when clk'event and clk = '1';
    process is
        variable v : arr(0 to 2)(1 to 4) := (X"a", X"b", X"c");
        variable e, f : bit_vector(1 to 4);
        variable s : arr(0 to 1)(1 to 4);
    begin
        clk <= '1';
        wait for 1 ns;
        assert o = X"1" and d = (X"2", X"3", X"4") severity failure;
        (e, s) := v;
        assert e = X"a" and s = (X"b", X"c") severity failure;
        (s, e) := v;
        assert e = X"c" and s = (X"a", X"b") severity failure;
        (v(1 to 2), v(0)) := v;
        assert v = (X"c", X"a", X"b") severity failure;
        split(v, f);
        assert f = X"c" severity failure;
        wait;
    end process;
end architecture;
