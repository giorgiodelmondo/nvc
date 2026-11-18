-- Analysed into library MYLIB: a component without a binding indication
-- whose entity is only in library WORK (lvdsim issue 10)
entity bind_lib1_wrap is
    port ( o : out bit );
end entity;

architecture test of bind_lib1_wrap is
    component bind_lib1_ip is
        port ( o : out bit );
    end component;
begin
    u : component bind_lib1_ip port map ( o => o );
end architecture;
