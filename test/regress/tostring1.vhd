entity tostring1 is
end entity;

architecture test of tostring1 is
begin
    process is
        variable r : real := 3.25;
        variable s : string(1 to 1) := "%";
    begin
        assert to_string(r, "%+f") = "+3.250000" severity failure;
        assert to_string(r, "%+08.2f") = "+0003.25" severity failure;
        assert to_string(r, "%-8.1e") = "3.2e+00 " severity failure;
        assert to_string(r, "%#.0f") = "3." severity failure;
        assert to_string(r, "% g") = " 3.25" severity failure;
        assert to_string(r, "%70.1f")'length = 70 severity failure;
        report to_string(r, s);         -- Error
        wait;
    end process;
end architecture;
