entity reg is
    generic ( INIT : bit := '0' );
    port ( clk, rst, d : in bit;
           q           : out bit );
end entity;

architecture test of reg is
    signal r, s : bit := INIT;
begin
    q <= r;                             -- 10

    p1: process (clk) is
    begin
        if clk'event and clk = '1' then  -- 14
            r <= d;                     -- 15
        end if;
    end process;

    p2: process (clk) is
        variable count : integer := 0;
    begin
        if clk = '1' then count := count + 1; end if;  -- 22
    end process;

    p3: process (clk, rst) is
    begin
        if rst = '1' then               -- 27
            s <= '0';
        elsif clk'event and clk = '1' then
            s <= d;                     -- 30
        end if;
    end process;
end architecture;

-------------------------------------------------------------------------------

entity tclbreak2 is
end entity;

architecture test of tclbreak2 is
    signal clk, rst, q1, q2 : bit;
    signal total, edges     : integer := 0;
begin
    clk <= not clk after 5 ns when now < 1 us;
    rst <= '1' after 12 ns, '0' after 17 ns;

    u1: entity work.reg port map ( clk, rst, q2, q1 );
    u2: entity work.reg generic map ( '1' ) port map ( clk, rst, q1, q2 );

    p4: process (clk) is
        variable n : integer := 0;
    begin
        n := n + 1;
        if n = 1 then                   -- 53
            total <= total + 1;
        elsif n = 2 then
            total <= total + 2;
        else
            total <= total + 3;
        end if;
        case clk is                     -- 60
            when '0' => total <= n;
            when '1' => edges <= edges + 1;
        end case;
    end process;
end architecture;
