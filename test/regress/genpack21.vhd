package genpack21_shape is
  generic (cols : positive := 3; name : string := "none");
  type row_t is array (0 to cols - 1) of natural;
  constant title : string := name;
  function total (r : row_t) return natural;
end package;
package body genpack21_shape is
  function total (r : row_t) return natural is
    variable res : natural := 0;
  begin
    for i in r'range loop
      res := res + r (i);
    end loop;
    return res;
  end total;
end package body;

package genpack21_shape4 is new work.genpack21_shape generic map (cols => 4, name => "four");

entity genpack21_leaf is
  generic (n : positive;
           package shape is new work.genpack21_shape
             generic map (cols => n, name => "four"));
  port (sum : out natural);
end entity;

architecture behav of genpack21_leaf is
  constant row : shape.row_t := (others => 2);
begin
  sum <= shape.total (row);
  assert shape.title = "four" report "bad title" severity failure;
end architecture;

entity genpack21 is
  generic (size : positive := 4);
end entity;

architecture test of genpack21 is
  signal s1, s2 : natural;
begin
  direct : entity work.genpack21_leaf
    generic map (n => size, shape => work.genpack21_shape4)
    port map (s1);
  process
  begin
    wait for 1 ns;
    assert s1 = 8 severity failure;
    wait;
  end process;
end architecture;
