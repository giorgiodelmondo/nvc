entity new1 is end entity;
architecture test of new1 is
begin
    process is
        type str_acc is access string;
        subtype nibble is string (1 to 6);
        subtype down is string (6 downto 1);
        constant k : natural := 5;
        variable s : str_acc;
        variable v : nibble;
    begin
        s := new string'(k to k + 6 => 's');
        assert s'left = 5 and s'right = 11 severity failure;
        s := new nibble'(1 => 'a', others => 'z');
        assert s.all = "azzzzz" and s'left = 1 severity failure;
        s := new nibble'(5 => 'a', 6 => 'b', 7 => 'c', 8 => 'd', 10 => 'f', 9 => 'e');
        assert s.all = "abcdef" severity failure;
        assert s'left = 1 and s'right = 6 severity failure;
        s := new nibble'(k to k + 6 - 1 => 'r');
        assert s'left = 1 and s'right = 6 severity failure;
        assert s.all = "rrrrrr" severity failure;
        v := (11 to 13 => 'a', 14 to 16 => 'b');
        assert v = "aaabbb" severity failure;
        s := new down'(1 => 'a', 2 => 'b', 3 => 'c', 4 => 'd', 5 => 'e', 6 => 'f');
        assert s'left = 6 and s'right = 1 severity failure;
        assert s.all = "fedcba" severity failure;
        wait;
    end process;
end architecture;
