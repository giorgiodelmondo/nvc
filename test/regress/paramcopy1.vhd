entity paramcopy1 is
end entity;

-- Scalar variable parameters are passed by copy, LRM 08 section 4.2.2.2
architecture test of paramcopy1 is
begin

    main: process is
        type int_vector is array (0 to 3) of integer;
        type int_ptr is access integer;

        variable i, k, g : integer;
        variable n       : natural;
        variable v       : int_vector;
        variable q       : int_ptr;

        procedure two (a, b : inout integer) is
        begin
            a := a + 1;
            assert b = 5 severity failure;
            b := b + 10;
        end procedure;

        procedure two_wait (a, b : inout integer) is
        begin
            a := a + 1;
            wait for 1 ns;
            assert b = 5 severity failure;
            b := b + 10;
        end procedure;

        procedure global (a : inout integer) is
        begin
            a := a + 1;
            assert g = 7 severity failure;
        end procedure;

        procedure index (a : inout integer) is
        begin
            a := a + 1;
            i := i + 1;
            a := a + 1;
        end procedure;

        procedure set (a : out integer; value : in integer) is
        begin
            a := value;
        end procedure;
    begin
        k := 5;
        two(k, k);
        assert k = 15 severity failure;

        k := 5;
        two_wait(k, k);
        assert k = 15 severity failure;

        g := 7;
        global(g);
        assert g = 8 severity failure;

        v := (5, 5, 5, 5);
        two(v(1), v(1));
        assert v = (5, 15, 5, 5) severity failure;

        v := (1, 2, 3, 4);
        i := 2;
        index(v(i));
        assert v = (1, 2, 5, 4) severity failure;
        assert i = 3 severity failure;

        q := new integer'(5);
        two(q.all, q.all);
        assert q.all = 15 severity failure;

        q.all := 5;
        two_wait(q.all, q.all);
        assert q.all = 15 severity failure;

        set(n, 3);
        assert n = 3 severity failure;

        report "the next call must fail";
        set(n, -1);              -- Error
        report "should not reach here";
        wait;
    end process;

end architecture;
