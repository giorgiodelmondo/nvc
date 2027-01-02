set -xe

# Escaped and unusual names of the top-level module
cat >a.v <<'END'
module \a+b.c ;
  initial $display("escaped");
endmodule
module _tb;
  initial $display("underscore");
endmodule
END

nvc -a a.v
nvc -e --no-save '\a+b.c ' -r | tee out.txt
grep escaped out.txt
nvc -e --no-save _tb -r | tee out.txt
grep underscore out.txt
