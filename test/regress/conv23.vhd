entity conv23_sub is
    port ( o : out integer := 3; io : inout integer := 3; i : in integer );
end entity;
architecture test of conv23_sub is
begin
    process begin
        wait for 1 ns;
        assert i = 3 severity failure;
        assert io = 3 severity failure;
        wait;
    end process;
end architecture;
entity conv23 is end entity;
architecture test of conv23 is
    type fv is ('Z','0','1','X');
    type fvv is array (natural range <>) of fv;
    constant c77 : fvv := ('1','0','1','0');
    function to_int (s : fvv) return integer is begin return 3; end function;
    function to_vec (s : integer) return fvv is begin return c77; end function;
    signal s1, s2 : fvv(0 to 3);
    signal s3 : fvv(0 to 3) := c77;
begin
    u : entity work.conv23_sub port map (
        to_vec(o) => s1,
        to_vec(io) => to_int(s2),
        i => to_int(s3));
    process begin
        wait for 1 ns;
        assert s1 = c77 severity failure;
        assert s2 = c77 severity failure;
        wait;
    end process;
end architecture;
