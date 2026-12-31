entity assign10 is
end entity;
architecture test of assign10 is
    type rec is record
        a, b : integer;
        v : bit_vector(1 to 2);
    end record;
begin
    process is
        variable v : bit_vector(3 downto 0) := "0100";
        variable r : rec := (1, 2, "10");
        variable x, y : integer;
        alias av : bit_vector(0 to 3) is v;
        function id (constant z : in bit_vector) return bit_vector is
        begin
            return z;
        end function;
        procedure swap (variable q : inout bit_vector) is
        begin
            (q(1), q(2)) := bit_vector'(q(2), q(1));
            (q(2), q(1)) := q;
        end procedure;
        variable two : bit_vector(1 to 2) := "10";
    begin
        (v(2), v(1)) := v(3 downto 2);
        assert v = "0010" severity failure;
        v := "0100";
        (v(2), v(1)) := id(v(3 downto 2));
        assert v = "0010" severity failure;
        v := "0100";
        (v(2), v(1)) := av(0 to 1);
        assert v = "0010" severity failure;
        v := "0110";
        (v(1 downto 0), v(3 downto 2)) := v;
        assert v = "1001" severity failure;
        (r.b, r.a, r.v) := r;
        assert r = (2, 1, "10") severity failure;
        (x, y, r.v) := r;
        assert x = 2 and y = 1 severity failure;
        two := "10";
        swap(two);
        assert two = "10" severity failure;
        wait;
    end process;
end architecture;
