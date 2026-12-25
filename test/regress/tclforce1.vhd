entity tclforce1 is
end entity;

architecture test of tclforce1 is
    signal clk    : bit;
    signal rst    : bit;
    signal vec    : bit_vector(3 downto 0);
    signal r      : real := 0.5;
    signal rises  : natural;            -- Rising edges of clk
    signal falls  : natural;
    signal last   : delay_length;       -- Time of the last rising edge
    signal vecs   : natural;            -- Events on vec
    signal seen   : bit_vector(3 downto 0);
    signal rst_at : delay_length;
    signal idle   : natural;
begin

    -- Statically sensitive
    count: process (clk) is
    begin
        if clk'event and clk = '1' then
            rises <= rises + 1;
            last <= now;
        elsif clk'event then
            falls <= falls + 1;
        end if;
    end process;

    -- Dynamically sensitive, sees the value set in the same delta cycle
    watch: process is
    begin
        wait on vec;
        assert vec'event and vec'last_event = 0 ns;
        vecs <= vecs + 1;
        seen <= vec;
    end process;

    reset: process is
    begin
        wait on rst;
        rst_at <= now;
    end process;

    tick: process is
    begin
        wait for 10 ns;                 -- The last event of the design
        idle <= 1;
        wait;
    end process;

end architecture;
