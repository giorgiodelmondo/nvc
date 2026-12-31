-- Allocators in a process sensitive to all signals
entity wait31 is
end entity;

architecture test of wait31 is
    type int_vec is array (natural range <>) of integer;
    type int_ptr is access int_vec;

    signal s, t : integer := 0;
begin
    process (all) is
        variable p : int_ptr;
    begin
        deallocate(p);
        p := new int_vec'(1, s);
        t <= p.all(1) + p(0);
        deallocate(p);
        p := new int_vec(1 to 3);
    end process;

    process is
    begin
        wait for 1 ns;
        assert t = 1 severity failure;
        s <= 5;
        wait for 1 ns;
        assert t = 6 severity failure;
        wait;
    end process;
end architecture;
