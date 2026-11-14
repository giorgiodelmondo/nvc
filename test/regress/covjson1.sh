set -xe

# Machine readable export of a coverage database
nvc -a $TESTDIR/regress/covjson1.vhd \
    -e --cover=statement,branch,toggle covjson1 -r
nvc --cover-export --format=json --relative=$TESTDIR/regress \
    -o covjson1.json covjson1.ncdb
diff -u $TESTDIR/regress/gold/covjson1.json covjson1.json
