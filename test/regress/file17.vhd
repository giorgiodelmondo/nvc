-- Reading after the last value of a file is an error
entity file17 is
end entity;

architecture test of file17 is
    type int_file is file of integer;
begin
    process is
        file f : int_file;
        variable x : integer;
    begin
        file_open(f, "file17.dat", write_mode);
        write(f, 5);
        file_close(f);
        file_open(f, "file17.dat", read_mode);
        read(f, x);
        assert x = 5;
        report "first";
        read(f, x);                     -- Error
        report "second";
        wait;
    end process;
end architecture;
