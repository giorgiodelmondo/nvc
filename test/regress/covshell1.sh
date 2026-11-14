set -xe

# The shell writes the run-time coverage counts when it ends, the same
# counts as a normal run
covexport() {
  nvc --cover-export --format=xml --relative=$TESTDIR/regress -o $1.xml $1.ncdb
}

nvc -a $TESTDIR/regress/covshell1.vhd \
    -e --cover=statement,branch --cover-file=run.ncdb covshell1 -r
covexport run

# Elaboration and the shell in one process, end of input
nvc -e --cover=statement,branch --cover-file=one.ncdb covshell1 -i <<EOT
run
EOT
covexport one
diff run.xml one.xml

# The shell started on its own, exit command
nvc -e --cover=statement,branch --cover-file=exit.ncdb covshell1
nvc -i covshell1 <<EOT
run
exit
EOT
covexport exit
diff run.xml exit.xml

# A script
echo run > script.tcl
nvc -e --cover=statement,branch --cover-file=do.ncdb covshell1 \
    --do script.tcl
covexport do
diff run.xml do.xml

# coverage save during the session; the end of the shell does not count
# the saved part twice
nvc -e --cover=statement,branch --cover-file=part.ncdb covshell1 \
    -r --stop-time=15ns
covexport part
nvc -e --cover=statement,branch --cover-file=save.ncdb covshell1 -i <<EOT
run 15 ns
coverage save snap.ncdb
coverage save -json
run
coverage save
EOT
covexport snap
diff part.xml snap.xml
covexport save
diff run.xml save.xml

# Counts of runs separated by restart add up
nvc --cover-merge -o twice.ncdb run.ncdb run.ncdb
covexport twice
nvc -e --cover=statement,branch --cover-file=rst.ncdb covshell1 -i <<EOT
run
restart
run
EOT
covexport rst
diff twice.xml rst.xml
! diff run.xml rst.xml

# The time in the reply is the time reached: the run ends at 30 ns
nvc -e --cover=statement,branch --cover-file=now.ncdb covshell1 -i \
    > now.txt <<EOT
run 1 ms
coverage save -json
EOT
grep -F '"now":30000000' now.txt
