entity mixlogic is
end entity;

architecture test of mixlogic is
    signal a, b, c, y : bit;
begin
    y <= a and b and c;                 -- OK
    y <= (a or b) and c;                -- OK
    y <= a xor b xor c xor a;           -- OK
    y <= not a and not b;               -- OK
    y <= a or b and c;                  -- Error
    y <= a and b xor c;                 -- Error
end architecture;
