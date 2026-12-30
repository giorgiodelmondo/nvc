entity mixed_gen1 is
end entity;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

architecture test of mixed_gen1 is
    component genmod is
        generic ( FLAG : boolean := true;
                  GAIN : real := 2.5;
                  BITV : std_logic := '1';
                  VEC  : std_logic_vector(7 downto 0) := X"a5";
                  W    : bit_vector := "101101";
                  N    : natural := 7 );
        port ( o_flag, o_gain, o_bit, o_vec, o_bits, o_n
                   : out std_logic_vector(31 downto 0) );
    end component;

    type slv_array is array (natural range <>) of
        std_logic_vector(31 downto 0);
    signal a, b, c, d : slv_array(1 to 6);
    signal o : slv_array(1 to 12);

    constant ON_C : boolean := 3 > 4;
    constant V_C  : std_logic_vector(7 downto 0) := (3 => '1', others => '0');

    function image(v : slv_array) return string is
    begin
        return integer'image(to_integer(unsigned(v(1)))) & " "
            & integer'image(to_integer(unsigned(v(2)))) & " "
            & integer'image(to_integer(unsigned(v(3)))) & " "
            & integer'image(to_integer(unsigned(v(4)))) & " "
            & integer'image(to_integer(unsigned(v(5)))) & " "
            & integer'image(to_integer(unsigned(v(6))));
    end function;
begin

    u1: component genmod                -- Default values from component
        port map ( a(1), a(2), a(3), a(4), a(5), a(6) );

    u2: component genmod
        generic map ( FLAG => ON_C, GAIN => 0.75 * 2.0, BITV => 'L',
                      VEC => V_C, W => "011", N => 2 + 3 )
        port map ( b(1), b(2), b(3), b(4), b(5), b(6) );

    g: for i in 1 to 2 generate
        u3: component genmod
            generic map ( FLAG => i = 1, GAIN => real(i) + 4.0,
                          VEC => std_logic_vector(to_unsigned(i + 9, 8)),
                          N => 2 * i )
            port map ( o(6*i-5), o(6*i-4), o(6*i-3), o(6*i-2), o(6*i-1), o(6*i) );
    end generate;

    c <= o(1 to 6);
    d <= o(7 to 12);

    test: process is
    begin
        wait for 1 ns;
        report image(a);
        report image(b);
        report image(c);
        report image(d);
        assert image(a) = "1 250 1 165 1581 7";
        assert image(b) = "0 150 0 8 771 5";
        assert image(c) = "1 500 1 10 1581 2";
        assert image(d) = "0 600 1 11 1581 4";
        wait;
    end process;

end architecture;
