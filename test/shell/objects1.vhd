entity objects1 is
end entity;

architecture test of objects1 is
    constant C : integer := 42;
    signal x : integer := 5;
begin

    b1: block is
        generic ( G : string := "abc" );
        generic map ( G => "hello" );
        signal y : bit_vector(1 to 3) := "101";
    begin
        p1: process is
            type t_rec is record
                a, b : integer;
            end record;
            variable v : t_rec := (1, 2);
        begin
            wait for 1 ns;
            v.a := v.a + 1;
        end process;
    end block;

end architecture;
