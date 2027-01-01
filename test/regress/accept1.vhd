package accept1_pack is
    type work is (foo, bar);            -- Does not hide library WORK
    type t_enum is (alpha, beta);
    alias t_alias is t_enum;
    type t_nat_vec is array (natural range <>) of natural;
    function sum (a : t_nat_vec) return natural;
    type t_arr is array (0 to 1) of sum natural;
    type t_rec is record
        a : sum natural;
        b : t_arr;
    end record;
end package;

package body accept1_pack is
    function sum (a : t_nat_vec) return natural is
        variable r : natural := 0;
    begin
        for i in a'range loop
            r := r + a(i);
        end loop;
        return r;
    end function;
end package body;

-------------------------------------------------------------------------------

use work.accept1_pack.t_alias;

package accept1_pack2 is
    constant c : t_alias := beta;       -- Literal visible through the alias
end package;

-------------------------------------------------------------------------------

use work.accept1_pack.all;

entity accept1_sub is
    port ( p : inout t_arr; q : inout t_rec );
end entity;

architecture test of accept1_sub is
begin
    p <= (3, 4);
    q <= (1, (2, 3));
end architecture;

-------------------------------------------------------------------------------

use work.accept1_pack.all;

entity accept1 is
end entity;

-- Valid names and declarations that were rejected
architecture test of accept1 is
    type t_mat is array (integer range <>, integer range <>) of integer;
    subtype t_mat2 is t_mat(1 to 2, 1 to 2);
    type t_bv_vec is array (natural range <>) of bit_vector;
    type t_bv_mat is array (natural range <>) of t_bv_vec;
    type t_ptr is access t_bv_vec;
    type t_pair is record
        x, y : natural;
    end record;
    type t_pairs is array (natural range <>) of t_pair;

    attribute attr : t_pairs;
    attribute attr of t_pair : type is ((8, 32), (9, 20), (10, 36));

    signal m22     : t_bv_mat(0 to 1)(0 to 2)(7 downto 0);
    signal m_elem  : m22'element'element;
    signal m_sub   : m22'subtype'element;
    signal p       : t_arr;
    signal q       : t_rec;
    signal gbus    : t_arr bus;
    signal greg    : t_arr register;
    signal en      : boolean := false;
    signal count   : t_nat_vec(0 to 2);

    procedure swap (p : inout t_mat2; ref, set : in t_mat2) is
    begin
        assert p = ref severity failure;
        p := set;
    end procedure;

    function get (x : natural) return natural is
    begin
        b1: block is
            variable v : natural := x;
        begin
            v := v + 1;
            return v;
        end block;
    end function;
begin

    u1: entity work.accept1_sub port map ( p, q );
    u2: entity work.accept1_sub port map ( p, q );

    g: for i in t_pair'attr'range generate
        count(i) <= t_pair'attr(i).x;
    end generate;

    b: block (en) is
    begin
        gbus <= guarded (1, 2);
        greg <= guarded (1, 2);
    end block;

    main: process is
        variable doit : work.accept1_pack.work;
        variable v    : t_mat2 := ((1, 2), (3, 4));
        variable ptr  : t_ptr;
    begin
        doit := bar;
        assert work.accept1_pack2.c = beta severity failure;
        assert m_elem'length = 8 severity failure;
        assert m_sub'length = 3 severity failure;

        ptr := new t_bv_vec(0 to 1)(1 to 5);
        assert ptr'element'length = 5 severity failure;

        swap(p(1, 1) => v(2, 2), p(1, 2) => v(2, 1),
             p(2, 1) => v(1, 2), p(2, 2) => v(1, 1),
             ref => ((4, 3), (2, 1)), set => ((9, 8), (7, 6)));
        assert v = ((6, 7), (8, 9)) severity failure;

        assert get(4) = 5 severity failure;

        wait for 1 ns;
        assert p = (6, 8) severity failure;
        assert q = (2, (4, 6)) severity failure;
        assert count = (8, 9, 10) severity failure;
        assert gbus = (0, 0) severity failure;
        en <= true;
        wait for 1 ns;
        assert gbus = (1, 2) and greg = (1, 2) severity failure;
        en <= false;
        wait for 1 ns;
        assert gbus = (0, 0) and greg = (1, 2) severity failure;
        wait;
    end process;

end architecture;
