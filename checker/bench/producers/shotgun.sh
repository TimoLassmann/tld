#!/bin/sh
# TLDCHECK-BENCH-DEV-CANARY 5e7996ab-16ad-4584-bb13-8b5d2d1ed28d
# shotgun TREE FINDINGS_FILE SNAPSHOT_ID: see shotgun.py (the wrapper has heldout.sh's signature).
exec uv run python -I "$(dirname "$0")/shotgun.py" "$@"
