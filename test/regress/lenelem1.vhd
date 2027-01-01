entity lenelem1 is
end entity;

-- The lengths of the elements must match too
architecture test of lenelem1 is
    type bv_array is array (natural range <>) of bit_vector;

    procedure copy (signal d : out bv_array; signal s : in bv_array) is
    begin
        d <= s;
    end procedure;

    signal s8     : bv_array(0 to 1)(7 downto 0);
    signal t8     : bv_array(1 to 2)(0 to 7) := (X"12", X"34");
    signal t4     : bv_array(0 to 1)(3 downto 0) := (X"1", X"2");
    signal n8, n4 : bv_array(1 to 0)(7 downto 0);
begin

    main: process is
    begin
        copy(s8, t8);
        copy(n8, n4);
        wait for 1 ns;
        assert s8 = (X"12", X"34") severity failure;
        report "the next call must fail";
        copy(s8, t4);            -- Error
        wait for 1 ns;
        report "should not reach here";
        wait;
    end process;

end architecture;
