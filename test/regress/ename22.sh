set -xe

# The process has no other statement than the wait
cat >a.vhd <<'END'
entity leaf is
end entity;
architecture a of leaf is
  signal v : bit_vector(3 downto 0);
begin
end architecture;

entity top is
end entity;
architecture a of top is
begin
  u : entity work.leaf;
  process
    alias v is << signal .top.u.nope : bit_vector(3 downto 0) >>;
  begin
    wait;
  end process;
end architecture;
END

! nvc --std=2008 -a a.vhd -e --no-save top -r 2>out.txt
grep "external name NOPE not found" out.txt
