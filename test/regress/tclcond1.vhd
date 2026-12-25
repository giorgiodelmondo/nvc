entity sub is
    generic ( STEP : integer );
    port ( clk : in bit;
           q   : out integer );
end entity;

architecture test of sub is
    type t_pair is record
        a, b : integer;
    end record;

    signal acc : integer := 0;
begin
    q <= acc;

    p1: process (clk) is
        variable total : integer := 0;
        variable v     : t_pair := (0, 0);

        procedure add (x : in integer) is
            variable old : integer := total;
        begin
            total := total + x;         -- 23
        end procedure;
    begin
        if clk = '1' then
            v.a := v.a + 1;             -- 27
            for i in 1 to 3 loop
                add(i);                 -- 29
                for j in 1 to 2 loop
                    v.b := v.b + STEP;  -- 31
                end loop;
            end loop;
            acc <= total;               -- 34
        end if;
    end process;
end architecture;

-------------------------------------------------------------------------------

entity tclcond1 is
end entity;

architecture test of tclcond1 is
    signal clk    : bit;
    signal q1, q2 : integer;
begin
    clk <= not clk after 5 ns when now < 100 ns;

    u1: entity work.sub generic map ( 1 ) port map ( clk, q1 );
    u2: entity work.sub generic map ( 2 ) port map ( clk, q2 );
end architecture;
