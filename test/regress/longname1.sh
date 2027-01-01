set -xe

# The names of these modules cannot be used as the names of files

NAME=abcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghij
NAME=$NAME$NAME$NAME$NAME$NAME

cat >longname1.v <<EOF
module $NAME;
  initial \$display("first");
endmodule

module ${NAME}x;
  initial \$display("second");
endmodule

module \\a/b::c* ;
  initial \$display("third %m");
endmodule

module longname1;
  $NAME u1 ();
  ${NAME}x u2 ();
  \\a/b::c* u3 ();
endmodule

module top$NAME;
  longname1 u ();
endmodule
EOF

nvc -a longname1.v
nvc -e longname1
nvc -r longname1 >out.txt
grep first out.txt
grep second out.txt
grep "third longname1.u3" out.txt

nvc -e top$NAME
nvc -r top$NAME >out2.txt
grep first out2.txt
grep second out2.txt
