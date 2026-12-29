-- The value of a return statement must belong to the result subtype
entity bounds56 is
end entity;

architecture test of bounds56 is
    subtype t_ptr is natural range 0 to 1;

    function next_ptr (p : natural) return t_ptr is
    begin
        return p + 1;
    end function;
begin
    process is
        variable v : natural := 0;
    begin
        v := next_ptr(v);
        report "v=" & integer'image(v);
        v := next_ptr(v);               -- Error
        report "v=" & integer'image(v);
        wait;
    end process;
end architecture;
