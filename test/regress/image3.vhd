-- 'IMAGE and 'VALUE of extended identifiers
entity image3 is
end entity;

architecture test of image3 is
    type t is (\Bb\, \bb\, Plain, 'x', \a b\, \it's\);
begin
    process is
        variable e : t;
    begin
        for i in t loop
            e := i;
            wait for 1 ns;
            assert t'value(t'image(e)) = e report t'image(e);
        end loop;
        e := \Bb\;
        assert t'image(e) = "\Bb\";
        e := \bb\;
        assert t'image(e) = "\bb\";
        e := Plain;
        assert t'image(e) = "plain";
        assert t'value(" PLAIN ") = Plain;
        assert t'value(" 'x' ") = 'x';
        wait;
    end process;
end architecture;
