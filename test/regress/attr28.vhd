-- Attributes of attributes with bounds only known at run time
entity attr28 is
end entity;

architecture test of attr28 is
    signal down : bit_vector(9 downto 3);

    type int_ptr is access integer;

    impure function get return int_ptr is
    begin
        return new integer'(42);
    end function;

    procedure check (v : bit_vector; l, r : integer) is
    begin
        assert v'range'left = l and v'range'right = r severity failure;
        assert v'reverse_range'left = r severity failure;
        assert not v'range'ascending severity failure;
    end procedure;

    procedure check_element (n : natural) is
        subtype sub_t is integer range n downto 2;
        type arr_t is array (0 to 1) of sub_t;
    begin
        assert arr_t'element'left = n severity failure;
        assert arr_t'element'high = n severity failure;
        assert not arr_t'element'ascending severity failure;
    end procedure;
begin

    process is
        variable i : integer;
    begin
        check_element(down'left);
        check(down, 9, 3);

        i := get.all;                   -- Used to crash
        assert i = 42 severity failure;
        wait;
    end process;

end architecture;
