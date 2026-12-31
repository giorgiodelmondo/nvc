entity record43 is
end entity;
architecture test of record43 is
    type urec is record
        a : bit_vector;
        c : bit;
    end record;
    type rec is record
        x, y : integer;
        v : bit_vector(1 to 2);
    end record;
    type int_vec is array (natural range <>) of integer;
    procedure p1 (variable o : inout urec) is
    begin
        o.a := not o.a;
        wait for 1 ns;
        o.c := not o.c;
    end procedure;
    procedure p2 (variable o : inout rec) is
    begin
        o.x := o.x + 1;
        wait for 1 ns;
        o.y := o.y + o.x;
        o.v := not o.v;
    end procedure;
    procedure p3 (variable o : inout int_vec) is
    begin
        for i in o'range loop
            o(i) := o(i) + 1;
            wait for 1 ns;
        end loop;
    end procedure;
begin
    process is
        variable a : bit_vector(3 downto 0) := "1100";
        variable c : bit := '1';
        variable x, y, z : integer := 5;
        variable v : bit_vector(1 to 2) := "10";
    begin
        p1(o.a => a, o.c => c);
        assert a = "0011" and c = '0' severity failure;
        p2(o.x => x, o.y => y, o.v => v);
        assert x = 6 and y = 11 and v = "01" severity failure;
        p3(o(1) => x, o(2) => y, o(3) => z);
        assert x = 7 and y = 12 and z = 6 severity failure;
        wait;
    end process;
end architecture;
