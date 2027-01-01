entity idxcons2 is
    generic ( n : integer := 0 );
end entity;

architecture test of idxcons2 is
    signal s : string(4 downto n);   -- Error
begin

    main: process is
    begin
        report "should not reach here";
        wait;
    end process;

end architecture;
