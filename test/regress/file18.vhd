-- Files of unconstrained arrays keep the length of each value
use std.textio.all;

entity file18 is
    generic ( w : integer := 5 );
end entity;

architecture test of file18 is
    type string_file is file of string;
    type vector_file is file of bit_vector;
    type rec is record
        x : integer;
        y : character;
    end record;
    type rec_vector is array (natural range <>) of rec;
    type rec_file is file of rec_vector;
    subtype fixed_vector is bit_vector(1 to w);
    type fixed_file is file of fixed_vector;
begin
    process is
        file sf : string_file;
        file vf : vector_file;
        file rf : rec_file;
        file ff : fixed_file;
        file tf : text;
        variable s : string(1 to 6);
        variable big : string(1 to 3000);
        variable b : bit_vector(7 downto 0);
        variable r : rec_vector(1 to 2);
        variable f : fixed_vector;
        variable l : line;
        variable n : natural;
    begin
        file_open(sf, "file18.dat", write_mode);
        write(sf, string'("hello"));
        write(sf, string'(""));
        write(sf, string'("ab"));
        big := (others => 'x');
        write(sf, big);
        write(sf, string'("end"));
        file_close(sf);

        file_open(sf, "file18.dat", read_mode);
        s := "------";
        read(sf, s, n);
        assert n = 5 and s = "hello-";
        assert not endfile(sf);
        read(sf, s, n);
        assert n = 0 and s = "hello-";
        read(sf, s, n);
        assert n = 2 and s = "abllo-";
        read(sf, s, n);                 -- The rest of the value is lost
        assert n = 3000 and s = "xxxxxx";
        read(sf, s, n);
        assert n = 3 and s = "endxxx";
        assert endfile(sf);
        file_close(sf);

        file_open(vf, "file18.dat", write_mode);
        write(vf, bit_vector'("101"));
        write(vf, bit_vector'("11110000"));
        file_close(vf);
        file_open(vf, "file18.dat", read_mode);
        read(vf, b, n);
        assert n = 3 and b(7 downto 5) = "101";
        read(vf, b, n);
        assert n = 8 and b = "11110000";
        assert endfile(vf);
        file_close(vf);

        file_open(rf, "file18.dat", write_mode);
        write(rf, rec_vector'(1 => (42, 'z')));
        write(rf, rec_vector'((1, 'a'), (2, 'b')));
        file_close(rf);
        file_open(rf, "file18.dat", read_mode);
        read(rf, r, n);
        assert n = 1 and r(1) = (42, 'z');
        read(rf, r, n);
        assert n = 2 and r = ((1, 'a'), (2, 'b'));
        file_close(rf);

        -- There is no length if the elements are constrained
        file_open(ff, "file18.dat", write_mode);
        write(ff, "10110");
        write(ff, "01001");
        file_close(ff);
        file_open(ff, "file18.dat", read_mode);
        read(ff, f);
        assert f = "10110";
        read(ff, f);
        assert f = "01001";
        assert endfile(ff);
        file_close(ff);

        -- Nor in a text file
        file_open(tf, "file18.dat", write_mode);
        write(tf, "some text" & LF);
        write(tf, "more" & LF);
        file_close(tf);
        file_open(tf, "file18.dat", read_mode);
        readline(tf, l);
        assert l.all = "some text";
        read(tf, s, n);
        assert n = 5 and s(1 to 5) = "more" & LF;
        assert endfile(tf);
        file_close(tf);
        wait;
    end process;
end architecture;
