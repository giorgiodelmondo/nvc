-- Attributes of a range with the prefix X'REVERSE_RANGE
entity attr26 is
end entity;

architecture test of attr26 is
    subtype down is bit_vector(7 downto 0);
    type two is array (1 to 3, 9 downto 5) of integer;
    signal s : down;

    procedure check(v : bit_vector; l, r : integer; asc : boolean) is
    begin
        assert v'reverse_range'left = r;
        assert v'reverse_range'right = l;
        assert v'reverse_range'ascending = not asc;
        assert v'reverse_range'low = v'low;
        assert v'reverse_range'high = v'high;
        assert v'range'left = l;
        assert v'range'right = r;
        assert v'range'ascending = asc;
    end procedure;
begin
    process is
        variable t : two;
        variable a : bit_vector(2 to 6);
    begin
        assert down'reverse_range'left = 0;
        assert down'reverse_range'right = 7;
        assert down'reverse_range'ascending;
        assert down'reverse_range'low = 0;
        assert down'reverse_range'high = 7;
        assert s'reverse_range'left = 0;
        assert t'reverse_range(1)'left = 3;
        assert not t'reverse_range(1)'ascending;
        assert t'reverse_range(2)'left = 5;
        assert t'reverse_range(2)'right = 9;
        assert t'reverse_range(2)'ascending;
        check(s, 7, 0, false);
        check(a, 2, 6, true);
        wait;
    end process;
end architecture;
