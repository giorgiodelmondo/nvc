entity descloc1_sub is
    generic ( WIDTH : natural := 4 );
    port ( clk : in bit;
           d   : in bit_vector(WIDTH - 1 downto 0);
           q   : out bit_vector(WIDTH - 1 downto 0) );
end entity;

architecture rtl of descloc1_sub is
    type pair_t is record
        x, y : bit;
    end record;

    signal r    : bit_vector(WIDTH - 1 downto 0);
    signal pair : pair_t;
    constant ZERO : bit_vector(WIDTH - 1 downto 0) := (others => '0');
begin
    reg: process (clk) is
        variable count : natural := 0;
    begin
        if clk'event and clk = '1' then
            r <= d;
            count := count + 1;
        end if;
    end process;

    q <= r when r /= ZERO else d;
    pair <= (d(0), d(1));

    g: for i in 0 to 1 generate
        signal t : bit;
    begin
        t <= d(i);
    end generate;
end architecture;

-------------------------------------------------------------------------------

entity descloc1 is
end entity;

architecture test of descloc1 is
    component descloc1_sub is
        generic ( WIDTH : natural );
        port ( clk : in bit;
               d   : in bit_vector(WIDTH - 1 downto 0);
               q   : out bit_vector(WIDTH - 1 downto 0) );
    end component;

    signal clk       : bit := '0';
    signal din, dout : bit_vector(3 downto 0);
    signal dout2     : bit_vector(3 downto 0);
begin
    uut: entity work.descloc1_sub
        generic map ( WIDTH => 4 )
        port map ( clk => clk, d => din, q => dout );

    u2: component descloc1_sub
        generic map ( WIDTH => 4 )
        port map ( clk => clk, d => din, q => dout2 );

    b: block is
        signal inner : bit;
    begin
        inner <= clk;
    end block;
end architecture;
