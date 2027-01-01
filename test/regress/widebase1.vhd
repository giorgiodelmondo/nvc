entity widebase1 is
end entity;

-- The range in an integer or floating-point type definition is that of a
-- subtype: the predefined operators are those of the base type which has a
-- larger range, LRM 08 section 5.2.3.1
architecture test of widebase1 is
    type t_small is range 0 to 10;
    type t_byte is range 0 to 200;
    type t_signed is range -500 to 500;
    type t_real is range -1.0 to 1.0;

    function id (x : t_byte) return t_byte is
    begin
        return x;
    end function;
begin

    main: process is
        variable s : t_small  := 7;
        variable b : t_byte   := 200;
        variable n : t_signed := 365;
        variable r : t_real   := 0.75;
    begin
        -- Intermediate results may be outside the declared range
        s := s + s - s;
        assert s = 7 severity failure;
        s := (s * s + s) / s - 1;
        assert s = 7 severity failure;
        s := s - 10 + 10;
        assert s = 7 severity failure;
        s := -s + 14;
        assert s = 7 severity failure;
        b := b + b - b;
        assert b = 200 severity failure;
        b := id(b + b - 399);
        assert b = 1 severity failure;
        b := 200;
        r := r + r - r;
        assert r = 0.75 severity failure;

        -- Comparisons
        assert b + b = 400 severity failure;
        assert b * b = 40000 severity failure;
        assert n * n = 133225 severity failure;
        assert abs (s - 9) = 2 severity failure;
        assert s ** 2 = 49 severity failure;
        assert (s ** 2) mod 10 = 9 severity failure;
        assert (s - 9) rem 2 = 0 severity failure;
        assert -s < 0 severity failure;
        assert r + r > 1.25 severity failure;
        assert not (s = 14) severity failure;

        -- Conversions
        assert integer(b + b) = 400 severity failure;
        assert real(b + b) = 400.0 severity failure;
        assert t_signed(b + b) = 400 severity failure;
        wait for 1 ns;
        s := s + s + s - s;             -- Error
        assert false report "not reached" severity failure;
        wait;
    end process;

end architecture;
