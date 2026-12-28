package wavelog1_pack is
    type rec is record
        a : integer;
        b : bit_vector(3 downto 0);
    end record;
    type rec_array is array (natural range <>) of rec;
    type int_array is array (0 to 3) of integer;
    signal total : integer := 0;
end package;

-------------------------------------------------------------------------------

use work.wavelog1_pack.all;

entity sub is
    port ( clk : in bit; q : out integer := 0 );
end entity;

architecture test of sub is
    signal n : integer := 0;
    signal r : rec := (0, "0000");
begin
    process (clk) is
    begin
        if clk'event and clk = '1' then
            n <= n + 1;
            q <= n;
            r.a <= n * 2;
        end if;
    end process;
end architecture;

-------------------------------------------------------------------------------

entity wavelog1 is
end entity;

use work.wavelog1_pack.all;

architecture test of wavelog1 is
    component sub is
        port ( clk : in bit; q : out integer := 0 );
    end component;

    signal clk : bit;
    signal q   : integer := 0;
    signal arr : rec_array(1 to 2) := (others => (0, "0000"));
    signal mem : int_array := (0, 0, 0, 0);
begin
    clk <= not clk after 5 ns;

    u1 : entity work.sub port map (clk, q);

    u2 : component sub port map (clk, open);

    process (clk) is
    begin
        if clk'event and clk = '1' then
            arr(1).a <= q;
            mem(q mod 4) <= q;
            total <= total + 1;
        end if;
    end process;
end architecture;
