-- Analysed into library WORK after bind_lib1_wrap.vhd (see bind_lib1.sh)
entity bind_lib1_ip is
    port ( o : out bit );
end entity;

architecture test of bind_lib1_ip is
begin
    o <= '1';
end architecture;

library mylib;

entity bind_lib1 is
end entity;

architecture test of bind_lib1 is
    signal o : bit;
begin
    u : entity mylib.bind_lib1_wrap port map ( o => o );

    check: process is
    begin
        wait for 1 ns;
        assert o = '1' report "component not bound to WORK.BIND_LIB1_IP";
        report "PASSED";
        wait;
    end process;
end architecture;
