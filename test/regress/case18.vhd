-- Choices whose value is an aggregate with a range, a constant with a
-- qualified expression or an alias of one
entity case18 is
end entity;

architecture test of case18 is
  constant k : bit_vector(1 to 4) := (2 to 3 => '1', others => '0');
  constant d : bit_vector(4 downto 1) := (3 downto 2 => '1', others => '0');
  constant q : bit_vector(1 to 2) := bit_vector'("10");
  alias al : bit_vector(1 downto 0) is q;

  function f (t : bit_vector(1 to 2)) return integer is
  begin
    case t is
      when k(2 to 3)            => return 1;
      when (1 to 2 => '0')      => return 2;
      when al                   => return 3;
      when others               => return 4;
    end case;
  end function;

  function g (t : bit_vector(1 to 4)) return integer is
  begin
    case t is
      when k                               => return 1;
      when (1 to 2 => '1', 3 to 4 => '0')  => return 2;
      when (3 to 4 => '1', others => '0')  => return 3;
      when (3 to 2 => '1', others => '1')  => return 4;
      when others                          => return 5;
    end case;
  end function;

  function h (t : bit_vector(1 to 2)) return integer is
  begin
    case t is
      when d(3 downto 2) => return 1;
      when d(2 downto 1) => return 2;
      when others        => return 3;
    end case;
  end function;

  signal s2 : bit_vector(1 to 2) := "11";
  signal s4 : bit_vector(1 to 4) := "0110";
begin

  process is
  begin
    assert f(s2) = 1;
    assert h(s2) = 1;
    assert g(s4) = 1;
    s2 <= "00";
    s4 <= "1100";
    wait for 1 ns;
    assert f(s2) = 2;
    assert h(s2) = 3;
    assert g(s4) = 2;
    s2 <= "10";
    s4 <= "0011";
    wait for 1 ns;
    assert f(s2) = 3;
    assert h(s2) = 2;
    assert g(s4) = 3;
    s2 <= "01";
    s4 <= "1111";
    wait for 1 ns;
    assert f(s2) = 4;
    assert g(s4) = 4;
    s4 <= "1010";
    wait for 1 ns;
    assert g(s4) = 5;
    report "done";
    wait;
  end process;

end architecture;
