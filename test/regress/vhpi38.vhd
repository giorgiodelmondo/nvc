entity vhpi38 is
end entity;

architecture test of vhpi38 is
    signal seq, copy : natural;
begin

    seq <= 1 after 1 ns, 2 after 2 ns, 3 after 3 ns, 4 after 4 ns,
           5 after 5 ns;

    copy <= seq;

end architecture;
