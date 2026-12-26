package mixtcl1_pack is
    type rec is record
        x, y : bit;
    end record;
end package;

-------------------------------------------------------------------------------

library ieee;
use ieee.std_logic_1164.all;
use work.mixtcl1_pack.all;

entity inner is
    port ( clk : in std_logic; q : out std_logic; r : in rec );
end entity;

architecture test of inner is
    component cell2 is
        port ( a : in std_logic; b : out std_logic );
    end component;
    signal n : std_logic := '1';
    signal cnt : integer := 7;
    signal s   : rec := ('1', '0');
begin
    u : component cell2 port map ( clk, q );
    p : process (clk)
        variable v : integer := 3;
    begin
        if rising_edge(clk) then
            v := v + 1;
            cnt <= cnt + 1;
        end if;
    end process;
end architecture;

-------------------------------------------------------------------------------

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.mixtcl1_pack.all;

entity mixtcl1 is
end entity;

architecture test of mixtcl1 is
    component filt is
        generic ( W : integer := 8 );
        port ( clk  : in std_logic;
               din  : in std_logic_vector(W - 1 downto 0);
               dout : out std_logic_vector(W - 1 downto 0) );
    end component;
    component same is
        port ( clk : in std_logic );
    end component;
    component twin is
        port ( clk : in std_logic );
    end component;
    component inner is
        port ( clk : in std_logic; q : out std_logic; r : in rec );
    end component;
    component spell is
        port ( din : in std_logic );
    end component;
    signal clk : std_logic := '0';
    signal din, dout : std_logic_vector(7 downto 0) := X"00";
    signal q : std_logic;
    signal r : rec := ('0', '1');
begin
    clk <= not clk after 5 ns;
    din <= std_logic_vector(unsigned(din) + 17) after 10 ns;
    u1 : component filt port map ( clk, din, dout );
    g : for i in 0 to 1 generate
        u : component filt generic map ( 4 )
            port map ( clk, din(3 downto 0), open );
    end generate;
    u2 : component same port map ( clk );
    u3 : component twin port map ( clk );
    u5 : component inner port map ( clk, q, r );
    u4 : component spell port map ( clk );
end architecture;
