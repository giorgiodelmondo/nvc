entity tclcond2 is
end entity;

architecture test of tclcond2 is
    type t_rec is record
        \f = 1\ : integer;
        g       : integer;
    end record;

    signal \Odd [x] $n\ : integer := 1;
    signal \v(1) x\     : bit_vector(3 downto 0) := "0101";
    signal \r and s\    : t_rec := (3, 4);
    signal \a\\b\       : integer := 2;
    signal plain        : integer := 0;
begin

    \b /k\ : block
        signal \and\ : integer := 7;
    begin
        \and\ <= 8 after 4 ns;
    end block;

    main: process is
        variable \my var\ : t_rec := (0, 0);
    begin
        wait for 1 ns;
        \Odd [x] $n\ <= 5;
        \v(1) x\ <= "0011";
        wait for 1 ns;
        \r and s\.\f = 1\ <= 9;
        \a\\b\ <= 1;
        for i in 1 to 3 loop
            \my var\.\f = 1\ := i;
            plain <= i;                 -- 34
            wait for 1 ns;
        end loop;
        wait;
    end process;

end architecture;
