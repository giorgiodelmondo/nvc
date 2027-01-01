set -e

# A library given with --lazy-map is only used if something names it

cat > p.vhd <<'EOF'
package p is constant c : integer := 7; end package;
entity leaf is end entity;
architecture a of leaf is begin
  process is begin report "leaf of far"; wait; end process;
end architecture;
EOF
cat > t.vhd <<'EOF'
library far;
entity t is end entity;
architecture a of t is begin
  process is begin report "c is " & integer'image(far.p.c); wait; end process;
end architecture;
EOF
cat > u.vhd <<'EOF'
entity u is end entity;
architecture a of u is
  component leaf is end component;
begin
  l : leaf;
end architecture;
EOF
echo 'module v; initial $display("v of far"); endmodule' > v.v
echo 'module w; v i(); endmodule' > w.v

nvc --work=far:dir1 -a p.vhd
nvc --work=far:dir1 -a v.v

M=--lazy-map=Far:dir1
nvc $M -a t.vhd -e t -r t > t.txt 2>&1
grep "c is 7" t.txt

nvc $M -a w.v
! nvc $M -e w > w.txt 2>&1 || exit 1
grep "module 'v' not found" w.txt
nvc --map=Far:dir1 -e w -r w | grep "v of far"

nvc $M -a u.vhd -e u -r u > u.txt 2>&1
! grep "leaf of far" u.txt || exit 1

nvc --lazy-map=far:nosuch -a u.vhd
! nvc --lazy-map=far:nosuch -a t.vhd > n.txt 2>&1 || exit 1
grep "FAR" n.txt
! nvc --lazy-map=work:dir1 -a u.vhd || exit 1
