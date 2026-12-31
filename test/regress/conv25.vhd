entity conv25 is
end entity;

architecture test of conv25 is
    type t_real2 is array (natural range <>, natural range <>) of real;
    type t_int2 is array (natural range <>, natural range <>) of integer;
    type t_bit2 is array (natural range <>, natural range <>) of bit;
    type t_bit2b is array (natural range <>, natural range <>) of bit;

    constant c1 : t_bit2(0 to 0, 3 downto 0) := (others => "1010");
    constant c2 : t_bit2b(0 to 0, 3 downto 0) := t_bit2b(c1);

    function to_real (v : integer_vector) return real_vector is
    begin
        return real_vector(v);
    end function;
begin

    process is
        subtype t_down is real_vector(3 downto 1);
        variable i : integer_vector(1 to 3) := (1, 2, 3);
        variable m : t_int2(0 to 1, 1 to 2) := ((1, 2), (3, 4));
        variable r : t_real2(0 to 1, 1 to 2);
        variable d : t_down;
    begin
        assert c2(0, 3) = '1' severity failure;
        assert c2(0, 0) = '0' severity failure;
        assert to_real(i) = (1.0, 2.0, 3.0) severity failure;
        assert to_real(i(2 to 3)) = (2.0, 3.0) severity failure;
        assert to_real(i)'left = 1 severity failure;
        d := t_down(i);
        assert d(3) = 1.0 and d(1) = 3.0 severity failure;
        r := t_real2(m);
        assert r(0, 2) = 2.0 and r(1, 1) = 3.0 severity failure;
        wait;
    end process;

end architecture;
