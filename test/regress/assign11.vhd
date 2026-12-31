entity assign11 is
end entity;
architecture test of assign11 is
    signal a, b, c : bit_vector(7 downto 0);
    type mat is array (natural range <>, natural range <>) of bit;
    signal m : mat(0 to 1, 2 downto 0) := (('1', '0', '0'), ('1', '1', '0'));
    signal p, q, r, s, t, u : bit;
begin
    (0 => b(7), 1 => b(6), 2 => b(5), 3 => b(4),
     4 => b(3), 5 => b(2), 6 => b(1), 7 => b(0)) <= a;
    (3 => c(3), 0 => c(0), 1 => c(1), 2 => c(2)) <= a(3 downto 0);
    (0 => (p, q, r), 1 => (0 => u, 2 => s, 1 => t)) <= m;
    process is
        variable v0, v1, v2 : bit;
        variable v : bit_vector(2 downto 0) := "110";
    begin
        a <= "11010010";
        wait for 1 ns;
        assert b = "11010010" severity failure;
        assert c(3 downto 0) = "0100" severity failure;
        assert (p & q & r) = "100" severity failure;
        assert (u & t & s) = "110" severity failure;
        (2 => v2, 0 => v0, 1 => v1) := v;
        assert v0 = '1' and v1 = '1' and v2 = '0' severity failure;
        wait;
    end process;
end architecture;
