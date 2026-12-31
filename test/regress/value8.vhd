use std.textio.all;
entity value8 is end entity;
architecture test of value8 is
    type freq is range -2147483647 to 2147483647
        units khz; mhz = 1000 khz; ghz = 1000 mhz; end units;
    procedure check_real (s : string; v : real) is
    begin
        assert real'value(s) = v
            report s & " gives " & real'image(real'value(s)) severity failure;
    end procedure;
    procedure check_time (s : string; v : time) is
        variable l : line;
        variable t : time;
        variable good : boolean;
    begin
        assert time'value(s) = v
            report s & " gives " & time'image(time'value(s)) severity failure;
        l := new string'(s & "x");
        read(l, t, good);
        assert good and t = v and l.all = "x" severity failure;
    end procedure;
    procedure check_int (s : string; v : integer) is
    begin
        assert integer'value(s) = v
            report s & " gives " & integer'image(integer'value(s))
            severity failure;
    end procedure;
    procedure bad_int (s : string) is
        variable l : line := new string'(s);
        variable v : integer;
        variable good : boolean;
    begin
        read(l, v, good);
        assert not good and l.all = s severity failure;
    end procedure;
    procedure bad_real (s : string) is
        variable l : line := new string'(s);
        variable v : real;
        variable good : boolean;
    begin
        read(l, v, good);
        assert not good and l.all = s severity failure;
    end procedure;
    procedure read_real (s : string; v : real) is
        variable l : line := new string'(s & " tail");
        variable r : real;
        variable good : boolean;
    begin
        read(l, r, good);
        assert good and r = v and l.all = " tail" severity failure;
    end procedure;
    procedure check_others is
        variable l : line := new string'("  2 true 10x");
        variable b : bit;
        variable v : boolean;
        variable w : bit_vector(1 to 3);
        variable good : boolean;
    begin
        read(l, b, good);
        assert not good and l.all = "  2 true 10x" severity failure;
        read(l, v, good);
        assert not good and l.all = "  2 true 10x" severity failure;
        l := new string'(" true  10x");
        read(l, v, good);
        assert good and v and l.all = "  10x" severity failure;
        read(l, w, good);
        assert not good and l.all = "  10x" severity failure;
        read(l, b, good);
        assert good and b = '1' and l.all = "0x" severity failure;
    end procedure;
begin
    process is
    begin
        check_others;
        check_real("-0.1", -0.1);
        check_real("4.9e-324", 4.9e-324);
        check_real("1.7976931348623157e308", 1.7976931348623157e308);
        check_real("1.0e-400", 0.0);
        check_real("12_345_678_901", 12345678901.0);
        check_real("9007199254740993", 9007199254740992.0);
        check_real("9007199254740995", 9007199254740996.0);
        check_real("16#1.8#e2", 384.0);
        check_real(" 2#0.0011#e4 ", 3.0);
        check_time("1.5 ns", 1500 ps);
        check_time(" -2.345 us", -2345 ns);
        check_time("0.0015e3 ns", 1500 ps);
        check_time("25e-1 ns", 2500 ps);
        check_time("12e2 ps", 1200 ps);
        check_time("0.1234 ps", 123 fs);
        check_time("1.25 hr", 75 min);
        check_time("0.9999999999999999999 hr", 3599999999999999999 fs);
        assert time'value("16#ff# ns") = 255 ns severity failure;
        assert freq'value("2.345 Mhz") = 2345 khz severity failure;
        assert freq'value("-2147483647 khz") = -2147483647 khz severity failure;
        check_int("+42", 42);
        check_int("-2147483648", -2147483648);
        check_int("16#ff#", 255);
        check_int("-2#1010#e2", -40);
        check_int("1_2e3", 12000);
        bad_int(" +");
        bad_int("-");
        bad_int("- 7");
        bad_int(" x");
        bad_real(" 1.x");
        bad_real("1.5e+");
        read_real("12345678901.5", 12345678901.5);
        read_real(" -7.142857142857143e-01", -7.142857142857143e-01);
        wait;
    end process;
end architecture;
