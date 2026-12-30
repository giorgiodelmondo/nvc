-- A choice of an aggregate can be a subtype indication with a range
entity agg17 is
end entity;

architecture test of agg17 is
  type t_chars is array (character range <>) of integer;
  type t_ints is array (integer range <>) of integer;

  constant c : t_chars('a' to 'f') := ('a' to 'c'                 => 1,
                                       character range 'd' to 'e' => 2,
                                       others                     => 3);

  signal s : t_ints(1 to 5) := (5 => 9, integer range 1 to 2 => 7,
                                natural range 4 downto 3 => 8);
begin

  process is
    variable v : t_ints(0 to 3);
  begin
    assert c = (1, 1, 1, 2, 2, 3);
    assert s = (7, 7, 8, 8, 9);
    v := (natural range 1 to 2 => s(1), others => s(5));
    assert v = (9, 7, 7, 9);
    report "done";
    wait;
  end process;

end architecture;
