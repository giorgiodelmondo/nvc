entity elemattr1 is end;
architecture a of elemattr1 is
  type rec is record a : bit_vector; end record;
  type arr is array (natural range <>) of rec;
  type rec2 is record x : integer; b : arr; end record;
  type arr2 is array (natural range <>) of rec2;
  signal s : arr(0 to 1)(a(7 downto 0));
  function f (b : arr) return natural is begin return b'element.a'length; end function;
  function g (b : arr2) return natural is
    variable c : natural := 0;
  begin
    for i in b'element.b'range loop c := c + 1; end loop;
    return c;
  end function;
  function h (b : arr2) return integer is begin return b'element.b'left * 1000 + b'element.b'high * 100 + b'element.b'low; end function;
  constant k : arr2(0 to 1)(b(5 downto 3)(a(1 to 9))) := (others => (1, (others => (a => (others => '0')))));
begin
  process begin
    assert f(s) = 8; assert s'element.a'length = 8; assert s'element.a'left = 7;
    assert g(k) = 3 report integer'image(g(k));
    assert h(k) = 5503 report integer'image(h(k));
    assert k'element.b'length = 3;
    report "PASSED"; wait; end process;
end;
