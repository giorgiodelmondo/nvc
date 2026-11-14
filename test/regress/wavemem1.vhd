entity wavemem1 is
end entity;

architecture test of wavemem1 is
    type state_t is (idle, busy, done);
    type state_array_t is array (0 to 3) of state_t;
    type int_array_t is array (0 to 3) of integer range 0 to 255;

    signal states : state_array_t := (others => idle);
    signal counts : int_array_t := (others => 0);
begin

    -- Only one element changes at each time: the others must not be
    -- written again
    main: process is
    begin
        wait for 1 ns;
        states(1) <= busy;
        counts(2) <= 5;
        wait for 1 ns;
        states(3) <= done;
        counts(0) <= 7;
        wait for 1 ns;
        states(1) <= idle;
        wait;
    end process;

end architecture;
