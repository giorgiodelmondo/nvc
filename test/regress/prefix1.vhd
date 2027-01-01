entity prefix1 is
end entity;

-- The name that follows is used to choose between overloaded functions and
-- to decide if F(X) is a call or an index, LRM 08 sections 8.1 and 12.5
architecture test of prefix1 is
    type t_rec1 is record
        b : integer;
    end record;

    type t_rec2 is record
        c : integer;
    end record;

    type t_outer1 is record
        a : t_rec1;
    end record;

    type t_outer2 is record
        a : t_rec2;
    end record;

    type t_ptr is access bit_vector;
    type t_ivec is array (natural range <>) of integer_vector;
    type t_ivec2 is array (natural range <>, natural range <>)
        of integer_vector;

    function f (x : integer) return t_rec1 is
    begin
        return (b => x);
    end function;

    function f (x : integer) return t_rec2 is
    begin
        return (c => x + 1);
    end function;

    function f (x : integer) return integer is
    begin
        return x + 2;
    end function;

    function g (x : integer := 1) return t_outer1 is
    begin
        return (a => (b => x));
    end function;

    function g (x : integer := 2) return t_outer2 is
    begin
        return (a => (c => x));
    end function;

    function ptr return t_ptr is
    begin
        return new bit_vector'("1011");
    end function;

    function ptr return integer is
    begin
        return 3;
    end function;

    function bits return bit_vector is
        constant r : bit_vector(0 to 3) := "0110";
    begin
        return r;
    end function;

    function one (x : integer := 0) return t_ivec is
    begin
        return (0 to 3 => (0 to 6 => 45 + x));
    end function;

    function two (x, y : integer := 0) return t_ivec2 is
    begin
        return (0 to 3 => (0 to 1 => (0 to 6 => y + 7)));
    end function;

    function vec return integer_vector is
    begin
        return (1, 2);
    end function;

    function vec (s : integer) return integer_vector is
    begin
        return (3, 4);
    end function;

    procedure part (x : in bit_vector(0 to 1); result : out integer) is
    begin
        result := 1;
    end procedure;

    procedure part (x : in string(1 to 2); result : out integer) is
    begin
        result := 2;
    end procedure;

    constant k : t_ivec2 := (0 to 3 => (0 to 1 => (0 to 6 => 9)));
begin

    main: process is
        variable b1, b2 : bit := '1';
        variable c1, c2 : character := 'x';
        variable i      : integer;
    begin
        -- Selected names
        assert f(3).b = 3 severity failure;
        assert f(3).c = 4 severity failure;
        assert f(3) = 5 severity failure;
        assert g.a.b = 1 severity failure;
        assert g.a.c = 2 severity failure;
        assert g(5).a.b = 5 severity failure;
        assert g(6).a.c = 6 severity failure;

        -- Access values
        assert ptr(1) = '0' severity failure;
        assert ptr(0 to 1) = "10" severity failure;
        assert ptr.all = "1011" severity failure;
        assert ptr = 3 severity failure;

        -- Indexes and slices of calls
        assert bits(2 to 3) = "10" severity failure;
        assert bits(bits'range) = "0110" severity failure;
        i := one(2)(5);
        assert i = 45 severity failure;
        i := two(2, 0)(5);
        assert i = 7 severity failure;
        i := vec(1);
        assert i = 2 severity failure;
        assert k(2, 0)(5) = 9 severity failure;
        assert k(2, 0)'length = 7 severity failure;

        -- Individual association
        part(x(0) => b1, x(1) => b2, result => i);
        assert i = 1 severity failure;
        part(x(1) => c1, x(2) => c2, result => i);
        assert i = 2 severity failure;
        wait;
    end process;

end architecture;
