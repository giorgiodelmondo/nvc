-- Attribute of a group
entity group1 is
end entity;

architecture test of group1 is
    signal a, b : bit;
    group pair is (signal, signal);
    group g1 : pair (a, b);
    attribute note : string;
    attribute note of g1 : group is "hello";
begin
    process is
    begin
        assert g1'note = "hello";
        wait;
    end process;
end architecture;
