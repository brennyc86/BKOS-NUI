#!/bin/sh
# Headless test van BKOS_NUI/slot.cpp (deuren, zones, modi, master/slave) met nagebootste headers.
# Geen Arduino nodig; klein en snel (dit is NIET de firmware compileren).   sh tools/test_slot/run.sh
set -e
hier=$(cd "$(dirname "$0")" && pwd); repo="$hier/../.."
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
cp "$hier"/mock/*.h "$hier/test_slot.cpp" "$repo"/BKOS_NUI/slot.cpp "$repo"/BKOS_NUI/slot.h "$repo"/BKOS_NUI/slot_regels.h "$tmp"/
g++ -std=c++17 -Wall -Wno-unused-function -Wno-misleading-indentation -I"$tmp" "$tmp/test_slot.cpp" "$tmp/slot.cpp" -o "$tmp/t"
"$tmp/t" && "$tmp/t" slave
