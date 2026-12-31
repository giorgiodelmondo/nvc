entity image4 is
end entity;

architecture test of image4 is
    type t is (Abc, \Ext\, \a\\b\, \\\\, 'x', \a b\);
begin
    process is
        variable e : t;
        variable c : character;
    begin
        for i in t loop
            e := i;
            assert t'value(t'image(e)) = e severity failure;
        end loop;

        e := \a\\b\;
        assert t'image(e) = "\a\\b\" severity failure;
        assert to_string(e) = "a\b" severity failure;
        e := \\\\;
        assert t'image(e) = "\\\\" severity failure;
        assert to_string(e) = "\" severity failure;
        e := \Ext\;
        assert t'image(e) = "\Ext\" severity failure;
        assert to_string(e) = "Ext" severity failure;
        e := Abc;
        assert to_string(e) = "abc" severity failure;
        e := 'x';
        assert to_string(e) = "x" severity failure;

        -- The string for a character is always the character itself
        for i in character loop
            c := i;
            assert to_string(c) = (1 => c) severity failure;
            assert character'value(character'image(c)) = c severity failure;
        end loop;

        wait;
    end process;
end architecture;
