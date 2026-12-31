-- Constants of an unconstrained subtype are locally static since VHDL-2008
entity case19 is
end entity;

architecture test of case19 is
    constant c0 : bit_vector := "00";
    constant c1 : bit_vector := "01";
    constant c2 : bit_vector := c0(0 to 0) & '1' & c1;
    signal   s  : bit_vector(1 downto 0);
    signal   r  : natural;
begin

    p1: process (s) is
    begin
        case s is
            when c0 => r <= 1;
            when c1 => r <= 2;
            when others => r <= 3;
        end case;
    end process;

    tst: process
        variable v : bit_vector(0 to 3) := "0101";
    begin
        wait for 1 ns;
        assert r = 1 severity failure;
        s <= "01";
        wait for 1 ns;
        assert r = 2 severity failure;
        s <= "10";
        wait for 1 ns;
        assert r = 3 severity failure;
        case v is
            when c2 => null;
            when others => assert false severity failure;
        end case;
        wait;
    end process;

end architecture;
