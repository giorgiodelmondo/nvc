entity attr31_sub is
    generic ( s, p, q : string );
end entity;
architecture rtl of attr31_sub is
begin
    process is
    begin
        assert s = ":attr31(sim):u1:" report s severity failure;
        assert p = ":attr31:u1:" report p severity failure;
        assert q = ":attr31(sim):g(3):u2:" report q severity failure;
        wait;
    end process;
end architecture;
entity attr31 is
end entity;
architecture sim of attr31 is
begin
    u1 : entity work.attr31_sub
        generic map ( u1'instance_name, u1'path_name, ":attr31(sim):g(3):u2:" );
    g : for i in 3 to 3 generate
        u2 : entity work.attr31_sub
            generic map ( u1'instance_name, u1'path_name, u2'instance_name );
    end generate;
    process is
    begin
        assert u1'instance_name = ":attr31(sim):u1:"
            report u1'instance_name severity failure;
        wait;
    end process;
end architecture;
