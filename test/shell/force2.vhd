entity force2 is
end entity;

architecture test of force2 is
    type mem_t is array (0 to 3) of bit_vector(1 to 2);
    signal m : mem_t := (others => "00");
begin
end architecture;
