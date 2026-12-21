#!/bin/sh
# builds & runs the host tests of the mesh, needs only a C compiler
# usage: tests/run.sh        (optional: PORTALORA=/path/to/PortaLoRa/LoRa 4 a compile check of the PortaLoRa example too)

set -e
here=$(cd "$(dirname "$0")" && pwd)
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT

${CC:-cc} -std=c11 -Wall -Wextra -Wpedantic -Werror -O1 -fsanitize=address,undefined \
    -I"$here/../include" "$here/test_mesh.c" "$here/../src/mesh.c" -o "$out/test_mesh"
"$out/test_mesh"

if [ -n "$PORTALORA" ]; then
    ${CC:-cc} -std=c11 -Wall -Wextra -Wpedantic -Werror -c -I"$here/../include" -I"$here/../examples/portalora/include" \
        -I"$PORTALORA" "$here/../examples/portalora/src/portalora_glue.c" -o "$out/portalora_glue.o"
    echo "examples/portalora compiles"
fi
