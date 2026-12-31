set -e

# The other switches for debugging the simulator: the text is not checked,
# only that it is there and that the simulation has the same result

R=$TESTDIR/regress

cat >c.vhd <<'EOT'
entity sub is
  port (i : in bit; o : out bit);
end entity;

architecture a of sub is
begin
  process (i) is
  begin
    if i = '1' then
      o <= '0';
    else
      o <= '1';
    end if;
  end process;
end architecture;

entity c is
end entity;

architecture a of c is
  signal x, y, z : bit;
  signal n : integer := 0;
begin
  u1 : entity work.sub port map (x, y);
  u2 : entity work.sub port map (y, z);

  process is
  begin
    for i in 1 to 20 loop
      x <= not x;
      n <= n + i;
      wait for 1 ns;
    end loop;
    report integer'image(n) & " " & bit'image(z);
    wait;
  end process;
end architecture;
EOT

cat >v.v <<'EOT'
module v;
  reg [99:0] a, b;
  reg [31:0] s;
  integer i;
  initial begin
    a = 100'h123456789abcdef0123456789;
    b = 1;
    s = 0;
    for (i = 0; i < 50; i = i + 1) begin
      a = a + b * i;
      b = (b << 1) ^ a;
      s = s + (a > b) + (a == b) + ^a;
    end
    $display("%h %h %0d", a, b, s);
  end
endmodule
EOT

run() {
  nvc --std=2008 -a c.vhd -e --cover --no-save c -r c 2>&1 </dev/null
  nvc -a v.v -e --no-save v -r v 2>&1 </dev/null
}

results() {
  grep -a -o -e 'Report Note.*' -e 'Note: .*[0-9] .[01].$' \
    -e '^[0-9a-f]\{25\} .*' $1 || true
}

run >plain.txt
results plain.txt >expect.txt
test $(wc -l <expect.txt) -eq 2

for sw in NVC_COVER_VERBOSE NVC_DRIVER_VERBOSE NVC_EXCL_VERBOSE \
          NVC_THREAD_VERBOSE NVC_OBJECT_VERBOSE NVC_LIB_VERBOSE \
          NVC_MODEL_VERBOSE NVC_GC_VERBOSE NVC_VHPI_VERBOSE \
          NVC_TREE_SIZES NVC_JIT_LOG NVC_GC_STRESS; do
  (
    export $sw=1 NVC_JIT_THRESHOLD=1
    run >$sw.txt || { echo "$sw failed"; tail -5 $sw.txt; exit 1; }
  )
  results $sw.txt | diff -u expect.txt - || { echo "$sw changes the result"; exit 1; }
done

# These choose another way to do the same work
for sw in NVC_VECTOR_INTRINSICS=0 NVC_JIT_INTRINSICS=0 NVC_IDLE_SKIP=0 \
          NVC_CONCURRENT_JOBS=1 NVC_MAX_THREADS=1 NVC_JIT_THRESHOLD=0; do
  (
    export $sw
    run >other.txt || { echo "$sw failed"; tail -5 other.txt; exit 1; }
  )
  results other.txt | diff -u expect.txt - || { echo "$sw changes the result"; exit 1; }
done

for f in NVC_COVER_VERBOSE NVC_JIT_LOG NVC_MODEL_VERBOSE; do
  test $(wc -c <$f.txt) -gt $(wc -c <plain.txt)
done

# Colours
printf 'entity e is\nend entitx;\n' >e.vhd
for colour in always never auto; do
  NVC_COLORS=$colour TERM=xterm nvc -a e.vhd >$colour.txt 2>&1 && exit 1
done
grep -q "$(printf '\033')" always.txt
! grep -q "$(printf '\033')" never.txt
TERM=dumb NVC_COLORS=always nvc -a e.vhd >dumb.txt 2>&1 && exit 1
exit 0
