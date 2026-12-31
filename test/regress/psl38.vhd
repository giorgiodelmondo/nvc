library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity psl38_sub is
    port ( clk, a, b : in bit );
    default clock is clk'event and clk = '1';
end entity;

architecture test of psl38_sub is
begin
    -- Fails at 11 ns
    assert always a -> next b report "a not followed by b";
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity psl38 is
end entity;

architecture test of psl38 is
    signal clk, a, b : bit;
    signal s : std_logic := '0';
    signal n : natural := 0;
    signal v : std_logic_vector(3 downto 0) := "0000";
begin
    -- Only a warning with --relaxed
    default clock is clk'event and clk = '1';

    clk <= not clk after 1 ns when now < 14 ns;

    process (clk) is
    begin
        if clk'event and clk = '1' then
            n <= n + 1;
            case n is
                when 1 => a <= '1';
                when 2 => a <= '0'; b <= '1'; s <= '1';
                when 3 => a <= '1'; b <= '0';
                when 4 => a <= '0'; s <= '0';
                when others => null;
            end case;
        end if;
    end process;

    v <= std_logic_vector(to_unsigned(n / 6, 4));

    c1 : cover {rose(s)} report "rose s";              -- 7 ns
    c2 : cover {fell(s)} report "fell s";              -- 11 ns
    c3 : cover {not stable(s)} report "changed s";     -- 7 ns, 11 ns
    c4 : cover {not stable(v)} report "changed v";     -- 13 ns
    c5 : cover {n >= 2 and stable(n)} report "bad";    -- Never
    c6 : assume always n < 100;
    c7 : restrict {s; s};

    u : entity work.psl38_sub port map ( clk, a, b );
end architecture;
