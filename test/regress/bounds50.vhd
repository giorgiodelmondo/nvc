-- Formal parameters and function results have the bounds of their declared
-- subtype when these are only known during simulation
entity bounds50 is
    generic ( lines : natural := 64 );
end entity;

architecture test of bounds50 is
    function log2 (n : natural) return natural is
        variable r : natural := 0;
    begin
        while 2 ** r < n loop
            r := r + 1;
        end loop;
        return r;
    end function;

    constant rbits : natural := log2(lines * 8);
    constant lbits : natural := log2(8);
    constant abits : natural := log2(lines * 64);

    subtype t_row is bit_vector(rbits - 1 downto 0);
    subtype t_low is bit_vector(lbits - 1 downto 0);
    subtype t_up is bit_vector(1 to lbits);
    type t_pair is array (natural range <>) of t_low;
    subtype t_pairs is t_pair(lbits downto lbits - 1);

    function low (row : t_row) return t_low is
    begin
        assert row'left = 8 and row'right = 0;
        return row(lbits - 1 downto 0);
    end function;

    function get_row (addr : bit_vector) return t_row is
    begin
        return addr(abits - 1 downto 3);
    end function;

    function first (v : t_up) return bit is
    begin
        return v(1);
    end function;

    function second (p : t_pairs) return t_low is
    begin
        return p(lbits - 1);
    end function;

    procedure set_low (row : inout t_row; b : bit) is
    begin
        row(0) := b;
    end procedure;

    procedure drive (signal s : out t_low; signal i : in t_low) is
    begin
        s(0) <= i(lbits - 1);
        s(lbits - 1 downto 1) <= "10";
    end procedure;

    signal addr : bit_vector(63 downto 0) := X"0000000000000718";
    signal wide : bit_vector(10 downto 0) := "00000000100";
begin

    drive(wide(10 downto 8), wide(2 downto 0));

    process is
        variable v : bit_vector(20 downto 1);
        variable p : t_pair(0 to 1) := ("001", "110");
    begin
        assert low(addr(abits - 1 downto 3)) = "011";
        assert low(get_row(addr)) = "011";
        assert get_row(addr)(8 downto 5) = "0111";
        assert first(addr(4 downto 2)) = '1';
        assert first(addr(5 downto 3)) = '0';
        assert second(p) = "110";
        set_low(v(12 downto 4), '1');
        assert v(4) = '1' and v(12) = '0';
        wait for 1 ns;
        assert wide(10 downto 8) = "101";
        report "PASSED";
        wait;
    end process;

end architecture;
