entity record42 is
end entity;
architecture test of record42 is
    type rec is record
        a : bit;
        w : bit_vector(1 to 2);
    end record;
    type urec is record
        v : bit_vector;
        c : bit;
    end record;
    procedure check (signal v : in rec; signal q : out bit_vector) is
    begin
        assert v.a = '1' and v.w = "01" severity failure;
        q <= v.w;
    end procedure;
    procedure pack (signal a : in bit; signal w : in bit_vector;
                    signal q : out bit_vector) is
    begin
        check(v.a => a, v.w => w, q => q);
    end procedure;
    procedure invert (signal i : in urec; signal o : out urec) is
    begin
        assert i.v'length = 4 severity failure;
        o.v <= not i.v;
        o.c <= not i.c;
    end procedure;
    signal sa, sc, rc : bit;
    signal sw, sq : bit_vector(1 to 2);
    signal sv, rv : bit_vector(3 downto 0) := "0101";
begin
    process is
    begin
        sa <= '1';
        sw <= "01";
        wait for 1 ns;
        pack(sa, sw, sq);
        invert(i.v => sv, i.c => sc, o.v => rv, o.c => rc);
        wait for 1 ns;
        assert sq = "01" severity failure;
        assert rv = "1010" and rc = '1' severity failure;
        wait;
    end process;
end architecture;
