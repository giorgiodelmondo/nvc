set -xe

# An error in the source or an empty environment variable must not stop
# the compiler

cat > t.vhd <<'END'
entity t is end entity;
architecture a of t is
    component c is port (x : in bit); end component;
begin
    process begin
        c;
        wait;
    end process;
end architecture;
END

nvc -a t.vhd > out 2>&1 && exit 1
cat out
grep "invalid procedure call statement" out

NVC_LIBPATH= nvc --version
