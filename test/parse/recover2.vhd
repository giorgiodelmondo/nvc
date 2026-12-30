entity recover2 is
end entity;

architecture test of recover2 is
    signal b : bit;
    signal k : integer;
begin

    g1: if recover2 generate            -- Error
    end generate;

    p1: process is
        type ft is file of integer;
        variable v : ft;                -- Error
    begin
        assert p1;                      -- Error
        wait until recover2;            -- Error
        for i in work loop              -- Error
        end loop;
        if g1 then                      -- Error
        end if;
        wait;
    end process;

end architecture;

entity recover3 is
    port ( p : (;                       -- Error
end entity;
