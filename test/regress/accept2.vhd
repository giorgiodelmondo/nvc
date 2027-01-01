-- Names which are valid and were not accepted

package accept2_comp is
    component cell is
        generic ( value : integer );
        port ( o : out integer );
    end component;
end package;

-------------------------------------------------------------------------------

entity accept2_sub is
    generic ( value : integer );
    port ( o : out integer );
end entity;

architecture test of accept2_sub is
    signal inner : integer := value * 2;
begin
    o <= value;
end architecture;

-------------------------------------------------------------------------------

package accept2_files is
    generic ( type elem_t is private;
              type file_t is file of elem_t );
    -- There is no "=" for a file type
    constant k : integer := 42;
end package;

-------------------------------------------------------------------------------

entity accept2_top is
end entity;

architecture test of accept2_top is
    use work.accept2_comp;

    package files is new work.accept2_files
        generic map ( elem_t => string, file_t => std.textio.text );

    type wrap_t is record
        v : integer;
    end record;

    function "-" (a, b : wrap_t) return wrap_t is
        variable r : wrap_t;
    begin
        -- An operator symbol as the prefix of an expanded name
        "-".r.v := "-".a.v - "-".b.v;
        return "-".r;
    end function;

    -- A relative pathname starts from the region of the declaration
    impure function get_inner return integer is
        alias i is << signal u.inner : integer >>;
    begin
        return i;
    end function;

    signal s1, s2, s3 : integer;
begin
    u: entity work.accept2_sub
        generic map ( 21 )
        port map ( s3 );

    b1: block
        use work.accept2_comp.all;
    begin
        u1: accept2_comp.cell
            generic map ( 5 )
            port map ( s1 );
        u2: cell
            generic map ( 6 )
            port map ( s2 );
    end block;

    b2: block
    begin
        p1: process
            variable w : wrap_t;
        begin
            wait for 1 ns;
            assert s1 = 5 severity failure;
            assert s2 = 6 severity failure;
            assert s3 = 21 severity failure;
            w := wrap_t'(v => 5) - wrap_t'(v => 3);
            assert w.v = 2 severity failure;
            assert get_inner = 42 severity failure;
            assert files.k = 42 severity failure;
            report "done";
            wait;
        end process;
    end block;
end architecture;

-------------------------------------------------------------------------------

configuration accept2 of accept2_top is
    for test
        for b1
            -- The prefix is visible directly in the architecture
            for u1 : accept2_comp.cell
                use entity work.accept2_sub(test);
            end for;
            -- The use clause of the block applies here as well
            for u2 : cell
                use entity work.accept2_sub(test);
            end for;
        end for;
    end for;
end configuration;
