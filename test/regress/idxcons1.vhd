entity idxcons1 is
    generic ( n : integer := 0 );
end entity;

architecture test of idxcons1 is
    type string_ptr is access string;
    signal s : string(4 downto n + 1);
begin

    main: process is
        variable p : string_ptr;
    begin
        assert s'length = 4 severity failure;
        p := new string(0 downto n + 1);      -- OK, null array
        assert p.all'length = 0 severity failure;
        report "the next allocation must fail";
        p := new string(4 downto n);          -- Error
        report "should not reach here";
        wait;
    end process;

end architecture;
