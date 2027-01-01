entity lenelem2 is
end entity;

-- All the elements of an aggregate must have the same length
architecture test of lenelem2 is
    type t_vec is array (natural range <>) of bit_vector;

    function get (n : natural) return bit_vector is
        variable r : bit_vector(1 to n) := (others => '1');
    begin
        return r;
    end function;
begin

    main: process is
        variable v : t_vec(0 to 1)(7 downto 0);
        variable n : natural := 8;
    begin
        v := (get(n), X"12");
        assert v(0) = X"ff" severity failure;
        assert v(1) = X"12" severity failure;
        v := (0 => get(n), 1 => get(n));
        v := (others => get(n));
        assert v(1) = X"ff" severity failure;
        n := 4;
        wait for 1 ns;
        v := (X"34", get(n));           -- Error
        assert false report "not reached" severity failure;
        wait;
    end process;

end architecture;
