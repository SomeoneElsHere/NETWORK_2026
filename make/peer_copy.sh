#!/bin/bash
if [ $# -lt 2 ]; then
    echo "Please specify a make command and the number of peer copies to perform it on."
    exit 1
fi

make_cmd=$1
count=$2
index=2

# https://www.baeldung.com/linux/bash-execute-variable-command
# https://www.w3schools.com/bash/bash_loops.php
# Run the make command on each peer copy
while [ "$index" -le "$count" ]; do
    eval '$make_cmd -f make/peer_copy.mk "PEER_IND=$index"'
    ((index++))
done