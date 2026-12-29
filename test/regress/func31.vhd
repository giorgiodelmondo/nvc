-- The result of a function passed to a procedure must not change when the
-- procedure modifies the object that the function returned
entity func31 is
end entity;

architecture test of func31 is
    type rec is record
        a : integer;
        b : bit_vector(1 to 4);
    end record;
    type int_vector is array (natural range <>) of integer;

    function same (x : bit_vector) return bit_vector is
    begin
        return x;
    end function;

    function same (x : int_vector) return int_vector is
    begin
        return x;
    end function;

    function same (x : rec) return rec is
    begin
        return x;
    end function;

    function tail (x : int_vector) return int_vector is
    begin
        return x(x'left + 1 to x'right);
    end function;
begin
    process is
        variable v : bit_vector(1 to 4) := "0001";
        variable n : int_vector(1 to 3) := (1, 2, 3);
        variable r : rec := (1, "0001");

        procedure p (constant x : in bit_vector) is
        begin
            v := "1111";
            assert x = "0001" report "array";
        end procedure;

        procedure p (constant x : in int_vector; e : int_vector) is
        begin
            n := (others => 9);
            assert x = e report "integer array";
        end procedure;

        procedure p (constant x : in rec) is
        begin
            r := (9, "1111");
            assert x.a = 1 report "record";
            wait for 1 ns;
            assert x.b = "0001" report "record";
        end procedure;

        impure function f (x : bit_vector) return boolean is
        begin
            v := "1111";
            return x = "0001";
        end function;
    begin
        p(same(v));
        v := "0001";
        p(bit_vector'(same(v)));
        v := "0001";
        assert f(same(v)) report "impure function";
        p(same(n), (1, 2, 3));
        n := (1, 2, 3);
        p(tail(n), (2, 3));
        p(same(r));
        assert v = "1111" and n = (9, 9, 9) and r = (9, "1111");
        wait;
    end process;
end architecture;
