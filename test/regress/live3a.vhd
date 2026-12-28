entity live3a is
end entity;

architecture test of live3a is
    signal s : string(1 to 5) := "abcde";
    signal i : integer := -1;
    signal b : bit_vector(1 to 9);
    signal c : character := NUL;
begin

    process is
    begin
        wait for 1 ns;
        s <= "a" & LF & CR & "\" & "e";
        wait for 1 ns;
        i <= integer'high;
        b <= "101010101";
        wait for 1 fs;
        c <= '\';
        s <= "\\\\\";
        wait for 2 hr;
        i <= 0;
        wait for 1 ns;
        wait;
    end process;

end architecture;
