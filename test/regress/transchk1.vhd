entity transchk1 is
end entity;

-- The value of a simple concurrent assignment must be checked
architecture test of transchk1 is
    signal i : integer := 5;
    signal n : natural;
    signal m : integer;
begin

    n <= i;
    m <= n;

    main: process is
    begin
        wait for 1 ns;
        assert n = 5 and m = 5 severity failure;
        report "the next assignment must fail";
        i <= -5;                 -- Error
        wait for 1 ns;
        report "should not reach here";
        wait;
    end process;

end architecture;
