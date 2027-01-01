entity latesub2 is
end entity;

entity latearch2 is
end entity;

architecture test of latearch2 is
begin

    u1: entity work.latesub2(missing);  -- Error, never analysed

end architecture;

architecture present of latesub2 is
begin
end architecture;
