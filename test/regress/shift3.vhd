-- Arithmetic shifts with a negative or large number of positions
entity shift3 is
end entity;

architecture test of shift3 is
    type bool_vector is array (natural range <>) of boolean;
    signal n : integer := -2;
    signal v : bit_vector(7 downto 0) := "10010110";
    signal w : bit_vector(1 to 3) := "011";
    signal e : bit_vector(1 to 0);
begin
    process is
    begin
        wait for 1 ns;
        assert v sla n = "11100101";
        assert v sra -n = "11100101";
        assert v sra n = "01011000";
        assert v sla -n = "01011000";
        assert v sll n = "00100101";
        assert v srl n = "01011000";
        assert w sla n = "000";
        assert w sra n = "111";
        assert w sla (n * 5) = "000";
        assert w sra (n * 5) = "111";
        assert w sla 0 = "011";
        assert w sra 0 = "011";
        assert e sla n = "";
        assert e sra n = "";
        assert bool_vector'(true, false, false) sla n
            = bool_vector'(true, true, true);
        for i in -9 to 9 loop
            assert v sla i = v sra (-i);
            assert w sla i = w sra (-i);
        end loop;
        wait;
    end process;
end architecture;
