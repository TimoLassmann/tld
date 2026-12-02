#!/bin/sh
# TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
# null TREE FINDINGS_FILE SNAPSHOT_ID: the reference producer that finds nothing. Same
# signature as heldout.sh's producer; writes the header and no rows.
printf 'producer\trun\tsnapshot\tfile\tline\tkind\twitness\tmessage\n' > "$2"
