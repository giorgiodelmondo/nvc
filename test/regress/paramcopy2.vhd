entity paramcopy2 is
end entity;

-- Variable parameters of an access type are passed by copy
architecture test of paramcopy2 is
    type int_ptr is access integer;

    procedure two (a, b : inout int_ptr) is
    begin
        assert a = null severity failure;
        a := new integer'(1);
        assert b = null severity failure;
        b := new integer'(2);
        assert a.all = 1 severity failure;
    end procedure;
begin

    main: process is
        variable p, q : int_ptr;

        procedure global (a : inout int_ptr) is
        begin
            a := new integer'(5);
            assert q = null severity failure;
        end procedure;
    begin
        two(p, p);
        assert p.all = 2 severity failure;

        global(q);
        assert q.all = 5 severity failure;
        wait;
    end process;

end architecture;
