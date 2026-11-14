-- SDF annotation of the timing generics of VITAL models

library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;

entity sdf1_inv is
    generic (
        tipd_a  : VitalDelayType01 := (0 ns, 0 ns);
        tpd_a_y : VitalDelayType01 := (1 ns, 1 ns) );
    port ( a : in std_ulogic; y : out std_ulogic );
    attribute VITAL_LEVEL0 of sdf1_inv : entity is true;
end entity;

architecture vital of sdf1_inv is
    signal a_ipd : std_ulogic := 'X';
begin
    wire_delay: block is
    begin
        VitalWireDelay(a_ipd, a, tipd_a);
    end block;

    behaviour: process (a_ipd) is
        variable y_zd : std_ulogic;
        variable glitch : VitalGlitchDataType;
    begin
        y_zd := not a_ipd;
        VitalPathDelay01(
            OutSignal => y, GlitchData => glitch, OutSignalName => "y",
            OutTemp => y_zd,
            Paths => (0 => (a_ipd'last_event, tpd_a_y, true)) );
    end process;
end architecture;

-------------------------------------------------------------------------------

library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;

entity sdf1_dff is
    generic (
        tpd_clk_q                   : VitalDelayType01 := (1 ns, 1 ns);
        tsetup_d_clk_noedge_posedge : VitalDelayType := 0 ns;
        thold_d_clk_noedge_posedge  : VitalDelayType := 0 ns;
        tpw_clk_posedge             : VitalDelayType := 0 ns;
        tperiod_clk_posedge         : VitalDelayType := 0 ns );
    port ( d, clk : in std_ulogic; q : out std_ulogic );
    attribute VITAL_LEVEL0 of sdf1_dff : entity is true;
end entity;

architecture vital of sdf1_dff is
begin
    behaviour: process (d, clk) is
        variable q_zd : std_ulogic := '0';
        variable glitch : VitalGlitchDataType;
        variable viol_d, viol_clk : X01 := '0';
        variable tdata : VitalTimingDataType := VitalTimingDataInit;
        variable pdata : VitalPeriodDataType := VitalPeriodDataInit;
    begin
        VitalSetupHoldCheck(
            Violation => viol_d, TimingData => tdata,
            TestSignal => d, TestSignalName => "d",
            RefSignal => clk, RefSignalName => "clk",
            SetupHigh => tsetup_d_clk_noedge_posedge,
            SetupLow => tsetup_d_clk_noedge_posedge,
            HoldHigh => thold_d_clk_noedge_posedge,
            HoldLow => thold_d_clk_noedge_posedge,
            CheckEnabled => true, RefTransition => 'R',
            HeaderMsg => "sdf1_dff", MsgSeverity => warning );
        VitalPeriodPulseCheck(
            Violation => viol_clk, PeriodData => pdata,
            TestSignal => clk, TestSignalName => "clk",
            Period => tperiod_clk_posedge, PulseWidthHigh => tpw_clk_posedge,
            CheckEnabled => true, HeaderMsg => "sdf1_dff",
            MsgSeverity => warning );
        if rising_edge(clk) then
            q_zd := d;
        end if;
        VitalPathDelay01(
            OutSignal => q, GlitchData => glitch, OutSignalName => "q",
            OutTemp => q_zd,
            Paths => (0 => (clk'last_event, tpd_clk_q, true)) );
    end process;
end architecture;

-------------------------------------------------------------------------------

library ieee;
use ieee.std_logic_1164.all;
use ieee.vital_timing.all;

entity sdf1_net is
    port ( a, d, clk : in std_ulogic; y, q : out std_ulogic );
end entity;

architecture netlist of sdf1_net is
    component sdf1_inv is
        generic (
            tipd_a  : VitalDelayType01 := (0 ns, 0 ns);
            tpd_a_y : VitalDelayType01 := (1 ns, 1 ns) );
        port ( a : in std_ulogic; y : out std_ulogic );
    end component;

    signal m : std_ulogic;
begin
    u1: component sdf1_inv port map ( a, m );
    u2: component sdf1_inv port map ( m, y );
    r1: entity work.sdf1_dff port map ( d, clk, q );
end architecture;

-------------------------------------------------------------------------------

library ieee;
use ieee.std_logic_1164.all;

entity sdf1 is
    generic ( mode : string := "none" );
end entity;

architecture test of sdf1 is
    signal a, d, clk, y, q : std_ulogic := '0';
    signal y_rise, q_rise : delay_length := 0 ns;
begin
    dut: entity work.sdf1_net port map ( a, d, clk, y, q );

    a <= '1' after 10 ns;
    d <= '1' after 20 ns;
    clk <= '1' after 21 ns, '0' after 23 ns, '1' after 31 ns;

    y_rise <= now when rising_edge(y) and now > 0 ns;
    q_rise <= now when rising_edge(q) and now > 0 ns;

    check: process is
    begin
        wait for 40 ns;
        report mode & ": y rises at " & time'image(y_rise)
            & ", q rises at " & time'image(q_rise);
        if mode = "none" then
            assert y_rise = 12 ns and q_rise = 22 ns;
        elsif mode = "min" then
            assert y_rise = 13250 ps and q_rise = 21500 ps;
        elsif mode = "typ" then
            assert y_rise = 15500 ps and q_rise = 21500 ps;
        elsif mode = "max" then
            assert y_rise = 17750 ps and q_rise = 21500 ps;
        end if;
        report "PASSED";
        wait;
    end process;
end architecture;
