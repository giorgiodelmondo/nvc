entity access16 is
end entity;

architecture test of access16 is
    type line is access string;

    -- The object designated by an access value of mode in can be modified
    procedure fill (variable msg : in line; c : in character) is
    begin
        msg.all := (msg'range => c);
        msg(2) := '-';
    end procedure;

    function f (x : integer := 1) return bit_vector is
    begin
        return "0110";
    end function;
begin
    process is
        variable l : line := new string'("abc");
    begin
        fill(l, 'x');
        assert l.all = "x-x";
        -- Slice of the result of a call without arguments
        assert f (integer range 0 to 1) = "01";
        wait;
    end process;
end architecture;
