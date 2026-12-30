package recover1_pack is
    type rec is record
        f : work.recover1_pack.all;     -- Error
    end record;
end package;

entity recover1 is
end entity;

architecture test of recover1 is
    type counter_t is protected
        procedure add;
    end protected;

    type counter_t is protected body
        procedure add is
        begin
        end procedure;
    end protected body;

    shared variable c : counter_t;
    alias sub is c.sub [];              -- Error

    type int_2d is array (natural range <>, natural range <>) of integer;
    signal s : int_2d(1 to 2, 1 to 2);
    signal b : bit;
    signal i : integer := recover1'pos(1);  -- Error
begin

    recover1 <= '1';                    -- Error

    sub;

    s <= (1 => 5, 2 => 6);              -- Error

    b <= '1' when recover1'value = 1;   -- Error

    process is
    begin
        recover1 := b;                  -- Error
        wait;
    end process;

end architecture;
