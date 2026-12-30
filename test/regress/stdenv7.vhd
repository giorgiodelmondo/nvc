use std.env.all;

entity stdenv7 is
end entity;

architecture test of stdenv7 is
    procedure check (t                              : time_record;
                     year, month, day, hour, minute : integer;
                     second, microsecond, yday      : integer;
                     weekday                        : dayofweek) is
    begin
        assert t.year = year report "year " & integer'image(t.year);
        assert t.month = month report "month " & integer'image(t.month);
        assert t.day = day report "day " & integer'image(t.day);
        assert t.hour = hour report "hour " & integer'image(t.hour);
        assert t.minute = minute report "minute " & integer'image(t.minute);
        assert t.second = second report "second " & integer'image(t.second);
        assert t.microsecond = microsecond
            report "microsecond " & integer'image(t.microsecond);
        assert t.dayofyear = yday report "yday " & integer'image(t.dayofyear);
        assert t.weekday = weekday
            report "weekday " & dayofweek'image(t.weekday);
    end procedure;
begin

    process is
        variable t, u : time_record;
        variable s    : real;
    begin
        t := gmtime(86400.25);
        check(t, 1970, 0, 2, 0, 0, 0, 250000, 1, friday);
        check(t + 0.5, 1970, 0, 2, 0, 0, 0, 750000, 1, friday);
        check(t + 0.75, 1970, 0, 2, 0, 0, 1, 0, 1, friday);
        check(t - 0.5, 1970, 0, 1, 23, 59, 59, 750000, 0, thursday);
        check(t + (-1.25), 1970, 0, 1, 23, 59, 59, 0, 0, thursday);
        check(t - 86400.0, 1970, 0, 1, 0, 0, 0, 250000, 0, thursday);
        check(t - 172800.0, 1969, 11, 31, 0, 0, 0, 250000, 364, wednesday);

        -- After the end of 32-bit time
        t := gmtime(4102444800.0);
        check(t, 2100, 0, 1, 0, 0, 0, 0, 0, friday);
        assert epoch(t) = 4102444800.0 report real'image(epoch(t));
        check(t + 58.0 * 86400.0, 2100, 1, 28, 0, 0, 0, 0, 58, sunday);
        check(t + 59.0 * 86400.0, 2100, 2, 1, 0, 0, 0, 0, 59, monday);

        -- Leap days, also before 1970
        check(gmtime(951782400.0), 2000, 1, 29, 0, 0, 0, 0, 59, tuesday);
        check(gmtime(-305164800.0), 1960, 4, 1, 0, 0, 0, 0, 121, sunday);
        check(gmtime(-2203891200.0), 1900, 2, 1, 0, 0, 0, 0, 59, thursday);
        for i in -300 to 300 loop
            s := real(i) * 8640123.0;
            t := gmtime(s);
            assert epoch(t) = s
                report real'image(s) & " " & real'image(epoch(t));
        end loop;

        -- These must work with any time zone and at any time of the year
        for i in 1 to 24 loop
            t := gmtime(1.0e9 + real(i) * 1.3e6);
            u := gmtime(localtime(t));
            assert u = t report integer'image(i);
            assert localtime(1.0e9 + real(i) * 1.3e6) = localtime(t);
        end loop;
        wait;
    end process;

end architecture;
