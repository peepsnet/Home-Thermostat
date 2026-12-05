#!/usr/bin/env bash
# Regenerate the KiCad project from tools/design.py.
# Needs: KiCad 7+ (kicad-cli, python3-pcbnew), python3 kiutils, freerouting jar (route step only).
#   ./build.sh place   -> thermostat.kicad_sch, placed board, bom.csv
#   ./build.sh route /path/to/freerouting.jar -> autoroute + GND pours
set -euo pipefail
cd "$(dirname "$0")"
T=tools
python3 $T/gen_sch.py thermostat.kicad_sch
python3 $T/gen_bom.py bom.csv
if [ "${1:-place}" = place ]; then /usr/bin/python3 $T/gen_pcb.py thermostat.kicad_pcb; fi
if [ "${1:-}" = route ]; then
  /usr/bin/python3 $T/gen_pcb.py /tmp/thermostat_placed.kicad_pcb
  /usr/bin/python3 $T/route.py /tmp/thermostat_placed.kicad_pcb thermostat.kicad_pcb "$2"
fi
