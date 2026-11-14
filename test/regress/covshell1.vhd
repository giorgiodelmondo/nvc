entity covshell1 is
end entity;

architecture test of covshell1 is
    signal n : integer := 0;
begin

    process is
    begin
        for i in 1 to 3 loop
            if i > 1 then
                n <= n + 1;
            end if;
            wait for 10 ns;
        end loop;
        wait;
    end process;

end architecture;
