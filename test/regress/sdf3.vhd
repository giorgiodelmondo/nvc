-- SDF annotation of a component which is bound by a configuration

library ieee;
use ieee.vital_timing.all;

entity sdf3_buf is
    generic ( tpd_a_y : VitalDelayType01 := (1 ns, 1 ns) );
    port ( a : in bit; y : out integer );
end entity;

architecture first of sdf3_buf is
begin
    y <= 1 after tpd_a_y(tr01) when a = '1';
end architecture;

architecture last of sdf3_buf is
begin
    y <= 2 after tpd_a_y(tr01) when a = '1';
end architecture;

-------------------------------------------------------------------------------

library ieee;
use ieee.vital_timing.all;

entity sdf3_ent is
end entity;

architecture test of sdf3_ent is
    component sdf3_buf is
        generic ( tpd_a_y : VitalDelayType01 := (1 ns, 1 ns) );
        port ( a : in bit; y : out integer );
    end component;

    signal a  : bit;
    signal y1 : integer := 0;
begin
    u1 : component sdf3_buf port map ( a, y1 );

    a <= '1' after 10 ns;

    check : process is
    begin
        wait on y1;
        wait for 0 ns;
        report "value " & integer'image(y1) & " at " & time'image(now);
        wait;
    end process;
end architecture;

-------------------------------------------------------------------------------

configuration sdf3 of sdf3_ent is
    for test
        for u1 : sdf3_buf use entity work.sdf3_buf(first); end for;
    end for;
end configuration;
