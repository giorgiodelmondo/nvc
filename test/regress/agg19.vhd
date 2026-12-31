-- Aggregates with OTHERS where only the elements of the subtype are
-- unconstrained
entity agg19 is
end entity;

architecture test of agg19 is
    type arr is array (natural range <>) of bit_vector;

    constant nbv : bit_vector(1 downto 0) := "01";
    constant c0  : arr(0 downto 1) := (others => nbv);
    constant c1  : arr(1 to 3) := (others => nbv);
    constant c2  : arr(3 downto 1) := (2 => "1100", others => "1010");

    function f (n : natural) return bit_vector is
        variable v : bit_vector(1 to n) := (others => '1');
    begin
        return v;
    end function;

    procedure proc (n : natural) is
        constant v : arr(0 to n) := (0 => f(n), others => f(n));
    begin
        assert v'length = n + 1 severity failure;
        assert v'element'length = n severity failure;
        assert v(n) = f(n) severity failure;
    end procedure;
begin

    tst: process
    begin
        assert c0'length = 0 and c0'element'length = 2 severity failure;
        assert c1'length = 3 and c1(1) = "01" and c1(3) = "01"
            severity failure;
        assert c2'left = 3 and c2(3) = "1010" and c2(2) = "1100"
            severity failure;
        assert c2(1) = "1010" and c2'element'length = 4 severity failure;
        proc(3);
        proc(6);
        wait;
    end process;

end architecture;
