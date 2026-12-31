set -xe

# The Tcl script library installed next to the program is used before the one
# whose directory was compiled into the Tcl library

unset TCL_LIBRARY

exe=$(command -v nvc)

cat >t.vhd <<'EOT'
entity t is end entity;
architecture a of t is begin end architecture;
EOT

nvc -a t.vhd -e t
echo 'puts "version=$tcl_version"' | nvc -i t > ver.txt 2>&1
version=$(sed -n 's/.*version=\([0-9.]*\).*/\1/p' ver.txt | tail -n 1)
test -n "$version"

lib=inst/lib/tcl$version
mkdir -p inst/bin $lib
cp "$exe" inst/bin/
echo 'set found_library $tcl_library' > $lib/init.tcl

echo 'puts "found=$found_library"' | inst/bin/nvc -i t > out.txt 2>&1
cat out.txt
grep "found=.*$lib" out.txt

# The environment variable comes first
mkdir other
echo 'set found_library other' > other/init.tcl
echo 'puts "found=$found_library"' \
   | TCL_LIBRARY=$PWD/other inst/bin/nvc -i t > out2.txt 2>&1
grep 'found=other' out2.txt
