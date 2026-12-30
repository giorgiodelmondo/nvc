library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;

-- Prints the values of the timing generics
entity sdf2_cell is
    generic (
        tipd_a              : VitalDelayType01 := (0 ns, 0 ns);
        tpd_a_y             : VitalDelayType01Z := (others => 0 ns);
        tpd_b_y             : VitalDelayType01Z := (others => 0 ns);
        tpd_en_y            : VitalDelayType01ZX := (others => 0 ns);
        tpd_c_y             : VitalDelayType := 0 ns;
        tpd_odd_y           : boolean := false;
        tsetup_d_clk        : VitalDelayType := 0 ns;
        tsetup_d_clk_posedge_posedge : VitalDelayType := 0 ns;
        thold_d_clk_negedge_posedge  : VitalDelayType := 0 ns;
        trecovery_rst_clk   : VitalDelayType := 0 ns;
        tremoval_rst_clk    : VitalDelayType := 0 ns;
        trecovery_set_clk   : VitalDelayType := 0 ns;
        tremoval_set_clk    : VitalDelayType := 0 ns;
        tpw_clk_posedge     : VitalDelayType := 0 ns;
        tpw_clk_negedge     : VitalDelayType := 0 ns;
        tpw_rst             : VitalDelayType := 0 ns;
        tperiod_clk_posedge : VitalDelayType := 0 ns;
        tskew_clk_rst_posedge_posedge : VitalDelayType := 0 ns;
        tperiod_clk         : VitalDelayType := 0 ns );
    port (
        a, b, c, d, en, odd, clk, rst, set : in std_ulogic := '0';
        y : out std_ulogic );
end entity;

architecture test of sdf2_cell is
begin
    process is
    begin
        assert tipd_a = (100 ps, 200 ps);
        -- One value, two values, three values
        assert tpd_c_y = 5 ps;
        assert tpd_a_y = (10 ps, 20 ps, 10 ps, 10 ps, 20 ps, 20 ps);
        assert tpd_b_y = (1 ps, 2 ps, 3 ps, 1 ps, 3 ps, 2 ps);
        -- The transitions to and from X follow from the first six
        assert tpd_en_y = (11 ps, 12 ps, 13 ps, 14 ps, 15 ps, 16 ps,
                           11 ps, 14 ps, 12 ps, 16 ps, 15 ps, 14 ps);
        assert not tpd_odd_y;
        assert tsetup_d_clk_posedge_posedge = 30 ps;
        assert tsetup_d_clk = 31 ps;
        assert thold_d_clk_negedge_posedge = 32 ps;
        assert trecovery_rst_clk = 40 ps;
        assert tremoval_rst_clk = 41 ps;
        assert trecovery_set_clk = 42 ps;
        assert tremoval_set_clk = 43 ps;
        assert tpw_clk_posedge = 50 ps;
        assert tpw_clk_negedge = 50 ps;
        assert tpw_rst = 51 ps;
        assert tperiod_clk_posedge = 60 ps;
        assert tperiod_clk = 61 ps;
        assert tskew_clk_rst_posedge_posedge = 70 ps;
        report "cell checked";
        wait;
    end process;
    y <= a;
end architecture;

-------------------------------------------------------------------------------

library ieee;
use ieee.std_logic_1164.all;

entity sdf2 is
end entity;

architecture test of sdf2 is
    signal y : std_ulogic;
begin
    u: entity work.sdf2_cell port map ( y => y );
end architecture;
