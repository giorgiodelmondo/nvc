-- F(X) is a call with the argument X or an element of the result of a call
-- without arguments; the type of X decides

entity callindex1 is
end entity;

architecture test of callindex1 is
    type int_vec_t is array (natural range <>) of integer;
    type char_map_t is array (character range <>) of integer;

    function foo return integer is
    begin
        return 1;
    end function;

    function foo return int_vec_t is
    begin
        return (3, 4);
    end function;

    function foo return char_map_t is
    begin
        return ('a' => 5, 'b' => 6);
    end function;

    function foo (x : bit) return integer is
    begin
        return 7;
    end function;

    type pt is protected
        impure function foo return int_vec_t;
        impure function foo (x : real) return integer;
        impure function foo (x : real) return int_vec_t;
    end protected;

    type pt is protected body
        impure function foo return int_vec_t is
        begin
            return (8, 9);
        end function;

        impure function foo (x : real) return integer is
        begin
            return 10;
        end function;

        impure function foo (x : real) return int_vec_t is
        begin
            return (11, 12);
        end function;
    end protected body;

    shared variable p : pt;
begin

    process is
        variable d : integer;
    begin
        d := foo(1);
        assert d = 4 severity failure;
        d := foo('b');
        assert d = 6 severity failure;
        d := foo(bit'('1'));
        assert d = 7 severity failure;
        d := p.foo(1);
        assert d = 9 severity failure;
        d := p.foo(1.0);
        assert d = 10 severity failure;
        wait;
    end process;

end architecture;
