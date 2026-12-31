-- Disconnection specifications with ALL and OTHERS
entity guard6 is
end entity;

architecture test of guard6 is
    type bv is array (natural range <>) of bit;
    function resolved (x : bv) return bit is
    begin
        if x'length = 0 then
            return '1';
        end if;
        for i in x'range loop
            if x(i) = '1' then
                return '1';
            end if;
        end loop;
        return '0';
    end function;
    subtype rbit is resolved bit;
    subtype rbit2 is resolved bit;

    signal s1, s2 : rbit bus;
    signal s3     : rbit2 bus;
    signal en     : boolean := true;
    disconnect s1 : rbit after 1 ns;
    disconnect others : rbit after 5 ns;
    disconnect all : rbit2 after 10 ns;
begin

    b: block (en) is
    begin
        s1 <= guarded '0';
        s2 <= guarded '0';
        s3 <= guarded '0';
    end block;

    tst: process
    begin
        wait for 20 ns;
        assert s1 = '0' and s2 = '0' and s3 = '0' severity failure;
        en <= false;
        wait for 2 ns;
        assert s1 = '1' and s2 = '0' and s3 = '0' severity failure;
        wait for 4 ns;
        assert s1 = '1' and s2 = '1' and s3 = '0' severity failure;
        wait for 5 ns;
        assert s1 = '1' and s2 = '1' and s3 = '1' severity failure;
        wait;
    end process;

end architecture;
