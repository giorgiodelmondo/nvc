library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity sub is
    generic (
        WIDTH : integer := 8;
        NAME  : string := "none";
        RATE  : real := 1.5;
        DELAY : time := 5 ns );
    port (
        clk   : in std_logic;
        q     : out unsigned(WIDTH - 1 downto 0) );
end entity;

architecture test of sub is
    type t_state is (IDLE, BUSY, DONE);
    type t_ram is array (0 to 2) of std_logic_vector(3 downto 0);
    type t_rec is record
        a : integer;
        b : std_logic_vector(1 downto 0);
    end record;
    type t_ints is array (natural range <>) of integer;
    type t_per_state is array (t_state) of integer;
    type t_recs is array (1 downto 0) of t_rec;

    constant DEPTH : integer := WIDTH * 2;
    constant TAB   : t_ints := (10, 20, 30);
    constant COST  : t_per_state := (1, 2, 3);

    signal state : t_state := IDLE;
    signal rec   : t_rec := (3, "10");
    signal cnt   : unsigned(WIDTH - 1 downto 0) := (others => '0');

    shared variable total : integer := 77;
begin
    q <= cnt;

    reg: process (clk) is
        constant K  : integer := 9;
        variable n  : integer := 0;
        variable r  : t_rec := (1, "01");
        variable m  : t_ram := (X"1", X"2", X"3");
        variable rs : t_recs := ((1, "00"), (2, "11"));
        variable u  : unsigned(WIDTH - 1 downto 0);
        variable p  : std.textio.line;
    begin
        if rising_edge(clk) then
            n := n + 1;
            r.a := n * 2;
            m(n mod 3) := X"f";
            u := cnt;
            cnt <= cnt + 1;
            total := total + 1;
            state <= BUSY;
        end if;
    end process;
end architecture;

-------------------------------------------------------------------------------

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity tclobj1 is
end entity;

architecture test of tclobj1 is
    signal clk : std_logic := '0';
    signal q   : unsigned(3 downto 0);
begin
    uut: entity work.sub
        generic map ( WIDTH => 4, NAME => "four" )
        port map ( clk, q );

    g: for i in 0 to 1 generate
        signal s : integer := i;
    begin
    end generate;

    clk <= not clk after 5 ns when now < 100 ns;
end architecture;
