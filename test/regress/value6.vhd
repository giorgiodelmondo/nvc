entity value6 is
end entity;

architecture test of value6 is
    type t_rec is record
        b : bit_vector(1 to 2);
        c : integer;
    end record;
begin

    process is
        variable v : t_rec;
    begin
        v := t_rec'value("(""01010101010101010101010101"",5)");  -- Error
        wait;
    end process;

end architecture;
