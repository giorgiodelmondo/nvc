-- The last line of a text file may end without a line feed
entity textio9 is
end entity;

use std.textio.all;

architecture test of textio9 is
    type char_file is file of character;

    procedure put (name, s : string) is
        file f : char_file open write_mode is name;
    begin
        for i in s'range loop
            write(f, s(i));
        end loop;
    end procedure;

    procedure check (name, s : string; lines, chars : natural) is
        file f     : text;
        variable l : line;
        variable nlines, nchars : natural := 0;
    begin
        put(name, s);
        file_open(f, name, read_mode);
        while not endfile(f) loop
            readline(f, l);
            nlines := nlines + 1;
            nchars := nchars + l'length;
        end loop;
        assert nlines = lines report integer'image(nlines) & " lines";
        assert nchars = chars report integer'image(nchars) & " characters";
    end procedure;

    constant long : string(1 to 300) := (others => 'x');
begin
    process is
        file f     : text;
        variable l : line;
    begin
        check("textio9.a", "one" & LF & "two", 2, 6);
        check("textio9.b", "one" & LF & "two" & LF, 2, 6);
        check("textio9.c", "one" & CR & LF & "two" & CR, 2, 6);
        check("textio9.d", "one", 1, 3);
        check("textio9.e", "", 0, 0);
        check("textio9.f", LF & LF & "x", 3, 1);
        check("textio9.g", long & LF & long, 2, 600);

        file_open(f, "textio9.a", read_mode);
        readline(f, l);
        readline(f, l);
        assert l.all = "two";
        report "last line";
        readline(f, l);                 -- Error
        report "not reached";
        wait;
    end process;
end architecture;
