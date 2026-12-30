-- Mirrors of arrays with several dimensions and descending ranges
use std.reflection.all;

entity reflect10 is
end entity;

architecture test of reflect10 is
    type t_matrix is array (natural range <>, integer range <>) of integer;
    type t_cube is array (0 to 1, 2 downto 0, 5 to 8) of integer;
begin
    process is
        variable m : t_matrix(0 to 1, -1 to 1) := ((1, 2, 3), (4, 5, 6));
        variable d : t_matrix(3 downto 1, 0 to 1) := ((1, 2), (3, 4), (5, 6));
        variable b : bit_vector(7 downto 0) := "10000010";
        variable c : t_cube;
        variable v : value_mirror;
        variable a : array_value_mirror;
    begin
        v := m'reflect;
        a := v.to_array;
        for i in 0 to 1 loop
            for j in -1 to 1 loop
                assert a.get(index(i), index(j)).to_integer.value
                    = integer(m(i, j));
            end loop;
        end loop;

        v := d'reflect;
        a := v.to_array;
        for i in 1 to 3 loop
            for j in 0 to 1 loop
                assert a.get(index(i), index(j)).to_integer.value
                    = integer(d(i, j));
            end loop;
        end loop;

        v := b'reflect;
        a := v.to_array;
        for i in b'range loop
            assert a.get(index(i)).to_enumeration.image = bit'image(b(i));
        end loop;

        for i in 0 to 1 loop
            for j in 0 to 2 loop
                for k in 5 to 8 loop
                    c(i, j, k) := i * 100 + j * 10 + k;
                end loop;
            end loop;
        end loop;
        v := c'reflect;
        a := v.to_array;
        for i in 0 to 1 loop
            for j in 0 to 2 loop
                for k in 5 to 8 loop
                    assert a.get(index(i), index(j), index(k)).to_integer.value
                        = integer(i * 100 + j * 10 + k);
                end loop;
            end loop;
        end loop;
        wait;
    end process;
end architecture;
