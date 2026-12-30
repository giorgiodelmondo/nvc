set -e

# The output of these pieces of VHDL, one per line, and the exit status when
# they are analysed, elaborated and run

cat > c.txt <<'EOF'
entity t is end; architecture a of t is constant c : integer := 16#zz#; begin  end;
entity t is end; architecture a of t is constant c : bit_vector := Y"12"; begin  end;
entity t is end; architecture a of t is type r is record a, b : integer; end record; signal s : r; subtype t is s.a'record; begin  end;
entity t is end; architecture a of t is subtype t is integer'foo; begin  end;
entity t is end; architecture a of t is signal s : bit; constant c : bit := s'delayed; begin  end;
entity t is end; architecture a of t is procedure p(signal s : in bit) is variable v : bit := s'delayed(1 ns); begin end; begin  end;
entity t is end; architecture a of t is function "and"(a : integer) return integer is begin return 1; end; begin  end;
entity t is end; architecture a of t is function "foo"(a : integer) return integer is begin return 1; end; begin  end;
entity t is end; architecture a of t is constant c : integer := (1, 2)(0); begin  end;
entity t is end; architecture a of t is constant c : integer := integer'(5)(1); begin  end;
entity t is end; architecture a of t is type t is array (1 to 3) of integer; constant c : t := (1 | 2 => 1, others => 2); constant d : t := (1 to 2 => 1, 3 => 5); constant e : t := (c'range => 7); begin p: process begin report t'image(e); wait; end process; end;
entity t is end; architecture a of t is type t is array (1 to 3) of integer; subtype i is integer range 1 to 3; constant c : t := (i => 4); begin p: process begin report integer'image(c(2)); wait; end process; end;
entity t is end; architecture a of t is type t is array (character) of integer; constant c : t := ('a' to 'c' => 1, character range 'd' to 'e' => 2, others => 0); begin p: process begin report integer'image(c('e')); wait; end process; end;
entity t is end; architecture a of t is type e is (a, b, c); type t is array (e) of integer; signal s : t; begin p: process begin s <= (a => 1, b to c => 2); wait for 1 ns; case s(a) is when 1 => report "one"; when others => null; end case; case e'(b) is when a to b => report "ab"; when c => null; end case; wait; end process; end;
entity t is end; architecture a of t is signal s : integer; begin p: process begin case s is when 1 to 0 => null; when 5 downto 3 => null; when others => report "o"; end case; case s is when integer'low to 0 => report "l"; when 1 to integer'high => null; end case; wait; end process; end;
entity t is end; architecture a of t is signal s : integer; begin p: process begin case s is when 1.5 => null; when others => null; end case; wait; end process; end;
entity t is end; architecture a of t is signal s : bit_vector(1 to 2); begin p: process begin case s is when "00" | "01" => null; when "1" => null; when others => null; end case; wait; end process; end;
entity t is end; architecture a of t is signal s : bit_vector(1 to 2); begin p: process begin case s is when "00" | "01" => null; end case; wait; end process; end;
entity t is end; architecture a of t is signal s : bit_vector(1 to 2); constant k : bit_vector(1 to 2) := "00"; constant kk : string(1 to 3) := "a" & "bc"; signal t : string(1 to 3) := "abc"; begin p: process begin case s is when k => report "k"; when ('0', '1') => null; when (1 => '1', others => '0') => null; when ('1' & '1') => null; end case; case t is when kk => report "kk"; when kk(1 to 2) & 'd' => null; when others => null; end case; wait; end process; end;
entity t is end; architecture a of t is constant k : bit_vector(1 to 4) := (2 to 3 => '1', others => '0'); signal t : bit_vector(1 to 2) := "11"; begin p: process begin case t is when k(2 to 3) => report "x"; when (1 to 2 => '0') => null; when (2 => '1', 1 => '0') => null; when others => null; end case; wait; end process; end;
entity t is end; architecture a of t is constant k : bit_vector(1 to 2) := bit_vector'("10"); alias al : bit_vector(1 downto 0) is k; signal t : bit_vector(1 to 2) := "10"; begin p: process begin case t is when al => report "x"; when others => null; end case; wait; end process; end;
entity t is end; architecture a of t is function f return bit_vector is begin return "10"; end; signal t : bit_vector(1 to 2) := "10"; begin p: process begin case t is when f => report "x"; when others => null; end case; wait; end process; end;
entity t is end; architecture a of t is use nosuch.all; begin  end;
entity t is end; architecture a of t is use work.nosuch.all; begin  end;
entity t is end; architecture a of t is use std.textio.nosuch; begin  end;
entity t is end; architecture a of t is use std.standard."foo"; begin  end;
entity t is end; architecture a of t is library nosuch; begin  end;
entity t is end; architecture a of t is component c is port (x : in bit); end component; begin u: c port map (x => open); end;
entity t is end; architecture a of t is component c is port (x : in bit; y : out bit); end component; signal s : bit; begin u: c port map (s, y => s, x => s); v: c port map (s, s, s); w: c port map (z => s); end;
entity t is end; architecture a of t is component c is generic (g : integer); port (x : in bit); end component; signal s : bit; begin u: c port map (s); v: c generic map (1, 2) port map (s); w: c generic map (h => 1) port map (s); end;
entity t is end; architecture a of t is component c is generic (g : integer); end component; begin u: c generic map (1.5); v: c generic map (g => 1, g => 2); end;
entity t is end; architecture a of t is for u : nosuch use open; begin  end;
entity t is end; architecture a of t is component c is end component; for u : c use entity work.nosuch; begin u: c; end;
entity t is end; architecture a of t is component c is end component; for u : c use open; for v : c use open; begin u: c; end;
entity t is end; architecture a of t is component c is end component; for all : c use open; for others : c use open; begin u: c; v: c; end;
entity t is end; architecture a of t is component c is end component; for v, u : c use configuration work.nosuch; begin u: c; v: c; end;
entity t is end; architecture a of t is  begin u: entity work.t2; end;
entity t is end; architecture a of t is  begin u: entity nosuch.t; end;
entity t is end; architecture a of t is  begin u: configuration work.nosuch; end;
entity t is end; architecture a of t is  begin u: component nosuch; end;
entity t is end; architecture a of t is  begin u: nosuch port map (1); end;
entity t is end; architecture a of t is  begin nosuch; end;
entity t is end; architecture a of t is procedure p is begin report "p"; end; begin p; q: p; postponed p; r: postponed p; end;
entity t is end; architecture a of t is procedure p(signal x : in bit) is begin report "p"; end; signal s : bit; begin p(s); p(x => s); s <= '1' after 1 ns; end;
entity t is end; architecture a of t is procedure p(x : in bit) is begin report "p"; end; signal s : bit; begin p(s, s); p; p(1); end;
entity t is end; architecture a of t is function f return integer is begin return 1; end; begin f; end;
entity t is end; architecture a of t is function f return integer is begin return 1; end; begin p: process begin f; wait; end process; end;
entity t is end; architecture a of t is function f(x : integer) return integer is begin return x; end; begin p: process begin report integer'image(f); wait; end process; end;
entity t is end; architecture a of t is function f(x : integer := 4) return integer is begin return x; end; begin p: process begin report integer'image(f); report integer'image(f(x => 7)); wait; end process; end;
entity t is end; architecture a of t is function f(x : integer) return integer is begin return x; end; function f(x : integer) return real is begin return 1.0; end; begin p: process begin report integer'image(f(1)); report real'image(f(1)); wait; end process; end;
entity t is end; architecture a of t is function f(x : integer) return integer is begin return x; end; function f(x : natural) return integer is begin return x; end; begin  end;
entity t is end; architecture a of t is type p is protected procedure x; impure function g return integer; end protected; type p is protected body variable v : integer; procedure x is begin v := v + 1; end; impure function g return integer is begin return v; end; end protected body; shared variable s : p; begin q: process begin s.x; s.x; report integer'image(s.g); s.nosuch; wait; end process; end;
entity t is end; architecture a of t is type p is protected procedure x; impure function g return integer; end protected; type p is protected body variable v : integer := 5; procedure x is begin v := v + 1; end; impure function g return integer is begin return v; end; end protected body; shared variable s : p; begin q: process begin s.x; report integer'image(s.g); s.x; report integer'image(s.g + s.g); wait; end process; end;
entity t is end; architecture a of t is type p is protected procedure x; end protected; shared variable s : p; begin  end;
entity t is end; architecture a of t is type p is protected end protected; signal s : p; begin  end;
entity t is end; architecture a of t is type p is protected body end protected body; begin  end;
entity t is end; architecture a of t is type p is protected end protected; type p is protected body end protected body; variable v : p; begin  end;
entity t is end; architecture a of t is type p is protected end protected; type p is protected body end protected body; type a is array (1 to 2) of p; begin  end;
entity t is end; architecture a of t is type l is access integer; begin q: process variable v : l; begin v := new integer; report integer'image(v.all); v := new integer'(5); report integer'image(v.all); deallocate(v); report boolean'image(v = null); report integer'image(v.all); wait; end process; end;
entity t is end; architecture a of t is type l is access bit_vector; begin q: process variable v, w : l; begin v := new bit_vector(1 to 3); report to_string(v.all); v := new bit_vector'("101"); w := v; w(2) := '1'; report to_string(v.all) & integer'image(v'length); v := new bit_vector; wait; end process; end;
entity t is end; architecture a of t is type r; type l is access r; type r is record a : integer; n : l; end record; begin q: process variable v : l; begin v := new r'(1, null); v.n := new r; v.n.a := 7; report integer'image(v.n.a); v.n.n.a := 1; wait; end process; end;
entity t is end; architecture a of t is type r; type l is access r; begin q: process variable v : l; begin v.a := 1; wait; end process; end;
entity t is end; architecture a of t is type l is access integer; signal s : l; begin  end;
entity t is end; architecture a of t is type l is access integer; constant s : l := null; begin  end;
entity t is end; architecture a of t is type f is file of integer; file h : f; begin q: process variable i : integer; variable s : file_open_status; begin file_open(s, h, "nosuch.bin", read_mode); report file_open_status'image(s); file_open(h, "x.bin", write_mode); write(h, 5); write(h, 6); file_close(h); file_open(h, "x.bin"); while not endfile(h) loop read(h, i); report integer'image(i); end loop; read(h, i); wait; end process; end;
entity t is end; architecture a of t is type f is file of integer; file h : f; begin q: process variable i : integer; begin read(h, i); wait; end process; end;
entity t is end; architecture a of t is type f is file of integer; file h : f open read_mode is "nosuch.bin"; begin  end;
entity t is end; architecture a of t is type f is file of bit_vector; file h : f; begin q: process variable i : bit_vector(1 to 2); variable n : natural; begin file_open(h, "y.bin", write_mode); write(h, bit_vector'("101")); write(h, bit_vector'("1")); file_close(h); file_open(h, "y.bin", read_mode); read(h, i, n); report integer'image(n) & to_string(i); read(h, i, n); report integer'image(n) & to_string(i); wait; end process; end;
entity t is end; architecture a of t is type r is record a : integer; end record; type f is file of r; file h : f; begin q: process variable i : r := (a => 3); begin file_open(h, "z.bin", write_mode); write(h, i); file_close(h); i.a := 0; file_open(h, "z.bin", append_mode); write(h, i); file_close(h); file_open(h, "z.bin", read_mode); read(h, i); report integer'image(i.a); wait; end process; end;
entity t is end; architecture a of t is type f is file of nosuch; begin  end;
entity t is end; architecture a of t is type f is file of f; begin  end;
entity t is end; architecture a of t is type l is access integer; type f is file of l; begin  end;
entity t is end; architecture a of t is type t is range 1.0 to 5; begin  end;
entity t is end; architecture a of t is type t is range 1 to 5.0; begin  end;
entity t is end; architecture a of t is type t is range 'a' to 'b'; begin  end;
entity t is end; architecture a of t is type t is range 10 downto 1; signal s : t; begin p: process begin report t'image(s) & t'image(t'low) & t'image(t'left); s <= t'(11); wait; end process; end;
entity t is end; architecture a of t is type t is range 0 to 100 units a; b = 10 a; c = 5 b; end units; begin p: process begin report t'image(3 b) & t'image(c); report integer'image(c / a); report t'image(2.5 * b); report t'image(c / 3); report t'image(t'val(7)); wait; end process; end;
entity t is end; architecture a of t is type t is range 0 to 100 units a; b = 10 x; end units; begin  end;
entity t is end; architecture a of t is type t is (a, b, a); begin  end;
entity t is end; architecture a of t is type t is (a, 'x', b); begin p: process begin report t'image('x') & t'image(t'succ(a)) & t'image(t'value("b")) & integer'image(t'pos('x')); report t'image(t'value("zz")); wait; end process; end;
entity t is end; architecture a of t is type t is array (integer range <>, integer range <>) of bit; signal s : t(1 to 2, 3 to 5); begin p: process begin report integer'image(s'length(2)) & integer'image(s'left(2)) & integer'image(s'right(1)); s <= (others => (others => '1')); wait for 1 ns; report bit'image(s(2, 5)); s(2) <= '0'; wait; end process; end;
entity t is end; architecture a of t is type t is array (integer range <>, integer range <>) of bit; signal s : t; begin  end;
entity t is end; architecture a of t is type t is array (integer range <>) of bit; signal s : t(1 to 3)(1 to 2); begin  end;
entity t is end; architecture a of t is type t is array (1 to 2) of bit; signal s : t(1 to 3); begin  end;
entity t is end; architecture a of t is type t is array (1 to 2) of bit_vector; signal s : t(open)(1 to 3); begin p: process begin s(1) <= "101"; wait for 1 ns; report to_string(s(1)) & to_string(s(2)); wait; end process; end;
entity t is end; architecture a of t is type r is record a : bit_vector; b : integer; end record; signal s : r(a(1 to 3)); subtype u is r(a(1 to 2)); signal v : u; begin p: process begin s.a <= "101"; wait for 1 ns; report to_string(s.a) & integer'image(v.a'length); wait; end process; end;
entity t is end; architecture a of t is type r is record a : bit_vector; b : integer; end record; signal s : r(b(1 to 3)); begin  end;
entity t is end; architecture a of t is type r is record a : bit_vector; b : integer; end record; signal s : r(z(1 to 3)); begin  end;
entity t is end; architecture a of t is type r is record a : bit_vector; b : integer; end record; signal s : r; begin  end;
entity t is end; architecture a of t is type r is record a : integer; a : bit; end record; begin  end;
entity t is end; architecture a of t is type r is record a, b : integer; end record; constant c : r := (1, 2, 3); constant d : r := (a => 1); constant e : r := (a => 1, a => 2, b => 3); constant f : r := (others => 1.0); constant g : r := (1, a => 2); begin  end;
entity t is end; architecture a of t is type r is record a, b : integer; end record; constant c : r := (a | b => 4); constant d : integer := r'(1, 2).b; begin p: process begin report integer'image(c.b); wait; end process; end;
entity t is end; architecture a of t is subtype s is integer range 1 to 5; subtype q is s range 2 to 9; begin  end;
entity t is end; architecture a of t is subtype s is bit_vector(1 to 3); subtype q is s(1 to 2); begin  end;
entity t is end; architecture a of t is subtype s is integer(1 to 3); begin  end;
entity t is end; architecture a of t is subtype s is resolved integer; function resolved(x : integer) return integer is begin return x; end; begin  end;
entity t is end; architecture a of t is type v is array (natural range <>) of integer; function rs(x : v) return integer is variable r : integer := 0; begin for i in x'range loop r := r + x(i); end loop; return r; end; signal s : rs integer; subtype u is rs integer range 0 to 9; signal w : u; begin s <= 1; s <= 2; p: process begin wait for 1 ns; report integer'image(s); wait; end process; end;
entity t is end; architecture a of t is type v is array (natural range <>) of bit_vector(1 to 2); function rs(x : v) return bit_vector is begin return x(x'left); end; signal s : rs bit_vector(1 to 2); begin s <= "01"; s <= "10"; p: process begin wait for 1 ns; report to_string(s); wait; end process; end;
entity t is end; architecture a of t is signal s : bit; begin s <= '1'; s <= '0'; end;
entity t is end; architecture a of t is signal s : bit; begin p: process begin s <= '1', '0' after 1 ns, '1' after 1 ns; wait; end process; end;
entity t is end; architecture a of t is signal s : bit; begin p: process begin s <= '1' after 2 ns, '0' after 1 ns; wait; end process; end;
entity t is end; architecture a of t is signal s : bit; begin p: process variable t : time := 2 ns; begin s <= '1' after t, '0' after 1 ns; wait; end process; end;
entity t is end; architecture a of t is signal s : bit; begin p: process variable t : time := -2 ns; begin s <= '1' after t; wait; end process; end;
entity t is end; architecture a of t is signal s : bit; begin p: process begin s <= reject 3 ns inertial '1' after 1 ns; wait; end process; end;
entity t is end; architecture a of t is signal s : bit; begin s <= transport '1' after 1 ns, '0' after 2 ns; p: process(s) begin report bit'image(s); end process; end;
entity t is end; architecture a of t is signal s : bit; signal g : boolean := true; begin b: block (g) begin s <= guarded '1' after 1 ns; process begin wait for 2 ns; report boolean'image(guard); wait; end process; end block; end;
entity t is end; architecture a of t is signal s : bit; begin s <= guarded '1'; end;
entity t is end; architecture a of t is signal s, t : bit; signal n : integer := 1; begin with n select s <= '1' when 1 | 2, '0' when 3 to 5, unaffected when others; t <= '1' when n = 1 else '0' when n = 2 else unaffected; p: process begin wait for 1 ns; report bit'image(s) & bit'image(t); wait; end process; end;
entity t is end; architecture a of t is signal s : bit; signal n : integer := 1; begin p: process begin with n select s <= '1' when 1, '0' when others; s <= '1' when n = 2 else '0' when n = 3; wait for 1 ns; report bit'image(s); wait; end process; end;
entity t is end; architecture a of t is signal s : bit_vector(1 to 4); begin p: process variable a, b : bit_vector(1 to 2); begin (a, b) := bit_vector'("0110"); report to_string(a) & to_string(b); (s(1), s(2 to 4)) <= bit_vector'("1100"); wait for 1 ns; report to_string(s); (a(1), a(1)) := bit_vector'("11"); wait; end process; end;
entity t is end; architecture a of t is signal s : bit; begin p: process begin force s <= '1'; wait; end process; end;
entity t is end; architecture a of t is signal s : bit; begin p: process begin s <= force '1'; wait for 1 ns; report bit'image(s); s <= release; wait for 1 ns; report bit'image(s); s <= force out '1'; s <= release in; 5 <= force '1'; wait; end process; end;
EOF

mkdir r
n=1000
while IFS= read -r line; do
  n=$((n + 1))
  printf '%s\n' "$line" > r/$n.vhd
done < c.txt

cat > one.sh <<'EOF'
for f in "$@"; do
  mkdir -p work.$f
  cd work.$f
  rc=0
  nvc --std=2008 --messages=compact -a ../r/$f -e t -r t --stop-time=1us \
    > ../r/$f.msg 2>&1 < /dev/null || rc=$?
  cd ..
  echo $rc > r/$f.rc
done
EOF

(cd r; ls *.vhd) | xargs -n 20 -P 8 sh one.sh

# The column of an error at run time depends on the options of the build

n=1000
while IFS= read -r line; do
  n=$((n + 1))
  printf '%s\n' "$line"
  printf 'exit %s\n' "$(cat r/$n.vhd.rc)"
  grep -v -a 'debug: ' r/$n.vhd.msg | head -n 12 \
    | sed -e 's/^[^ ]*[.]vhd:/  :/' \
          -e 's/^  :1:[0-9]*: fatal: \([0-9(]\)/  fatal: \1/' || true
done < c.txt > out.txt

diff -u $TESTDIR/regress/gold/syntax10.txt out.txt
