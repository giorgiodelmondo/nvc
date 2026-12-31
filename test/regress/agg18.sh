set -xe

# Checks of aggregates and qualified expressions when the bounds of the
# subtype are only known after elaboration

cat >agg18.vhd <<'END'
entity agg18 is
    generic ( K, T : natural := 0 );
end entity;

architecture test of agg18 is
begin
    process is
        constant n : natural := 2 + T / 100;
        subtype pair is string (1 to n);
        subtype hello is string (1 to 5);
        type str_acc is access string;
        variable s : str_acc;
        variable v : pair;
        variable m : integer := -1;

        procedure check (x : string) is
            constant c : hello := hello'(x);
        begin
            assert c = x severity failure;
        end procedure;
    begin
        case K is
            when 0 =>
                v := ('a', 'b');
                assert v = "ab" severity failure;
                v := (2 => 'c', 3 => 'd');
                assert v = "cd" severity failure;
                s := new pair'(2 => 'e', 3 => 'f');
                assert s'left = 1 and s.all = "ef" severity failure;
                v := (T + 1 to T + 2 => 'g');
                assert v = "gg" severity failure;
                check("hello");
            when 1 => v := ('a', 'b', 'c');
            when 2 => v := pair'('a', 'b', 'c');
            when 3 => s := new pair'('a', 'b', 'c');
            when 4 => v := (3 => 'a', 4 => 'b', 5 => 'c');
            when 5 => v := (1 => 'a');
            when 6 => v := (1 to 3 => 'a');
            when 7 => s := new pair'(T to n => 'a');
            when 8 => v := (1 => v(2));
            when 9 => check("hell");
            when 10 => report integer'image(natural'(m));
            when others => null;
        end case;
        report "case " & integer'image(K) & " " & v;
        wait;
    end process;
end architecture;
END

nvc -a agg18.vhd
nvc -e --no-save agg18 -r

for k in 1 2 3 4 5 6 7 8 9; do
  ! nvc -e --no-save -gK=$k agg18 -r 2>err$k.txt
  cat err$k.txt
  grep "length [0-9]* does not match" err$k.txt
done

! nvc -e --no-save -gK=10 agg18 -r 2>err10.txt
cat err10.txt
grep "value -1 outside of NATURAL range" err10.txt
