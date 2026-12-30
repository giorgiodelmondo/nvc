-- 'BASE keeps the bounds of the type and the limits of 'SUCC, 'PRED,
-- 'LEFTOF and 'RIGHTOF
entity attr27 is
end entity;

architecture test of attr27 is
    type color is (red, green, blue, white);
    subtype mid is color range green to blue;
    subtype rev is integer range 7 downto 2;
begin
    process is
        variable c : color := green;
        variable i : integer := 4;
    begin
        assert mid'base'left = red;
        assert mid'base'right = white;
        assert rev'base'left = integer'left;
        assert color'succ(c) = blue;
        assert color'pred(c) = red;
        assert color'leftof(c) = red;
        assert color'rightof(c) = blue;
        assert rev'succ(i) = 5;
        assert rev'pred(i) = 3;
        assert rev'leftof(i) = 5;
        assert rev'rightof(i) = 3;
        c := color'succ(color'succ(c));
        assert c = white;
        wait for 1 ns;
        c := color'succ(c);             -- Error
        assert false severity failure;
        wait;
    end process;
end architecture;
