entity value7 is
end entity;

architecture test of value7 is
    function dbl (x : integer) return integer is
    begin
        return x * 2;
    end function;

    constant m : integer := dbl(2);

    type t_rec is record
        a : bit_vector(1 to m);
        b : integer;
    end record;
begin

    process is
        variable v : t_rec;
    begin
        v := t_rec'value("(""0101"",5)");  -- Error
        wait;
    end process;

end architecture;
