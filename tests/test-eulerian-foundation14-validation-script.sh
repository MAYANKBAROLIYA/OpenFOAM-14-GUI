#!/usr/bin/env bash
set -Eeuo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd -P)
TMP=$(mktemp -d "${TMPDIR:-/tmp}/cfdw-eulerian-validation-mock.XXXXXX")
trap 'rm -rf "$TMP"' EXIT

mkdir -p "$TMP/bin" "$TMP/case/system" "$TMP/case/constant" "$TMP/case/0"
cat > "$TMP/bin/foamVersion" <<'MOCK'
#!/usr/bin/env bash
echo 'OpenFOAM-14'
MOCK
cat > "$TMP/bin/foamDictionary" <<'MOCK'
#!/usr/bin/env bash
if [[ " $* " == *" -entry solver "* ]]; then
    echo multiphaseEuler
else
    echo unexpected foamDictionary invocation >&2
    exit 9
fi
MOCK
cat > "$TMP/bin/checkMesh" <<'MOCK'
#!/usr/bin/env bash
echo 'Mesh OK.'
MOCK
cat > "$TMP/bin/foamRun" <<'MOCK'
#!/usr/bin/env bash
set -euo pipefail
mkdir -p 0.01 postProcessing/alphaBounds_water/0 postProcessing/alphaVolume_water/0 \
    postProcessing/alphaBounds_air/0 postProcessing/alphaVolume_air/0
for phase in water air; do
    printf 'alpha %s\n' "$phase" > "0.01/alpha.$phase"
    printf 'U %s\n' "$phase" > "0.01/U.$phase"
    printf 'Time min max\n0.01 0 1\n' > "postProcessing/alphaBounds_$phase/0/fieldMinMax.dat"
    printf 'Time volIntegrate(alpha)\n0.01 0.5\n' > "postProcessing/alphaVolume_$phase/0/volFieldValue.dat"
done
printf 'p_rgh\n' > 0.01/p_rgh
echo 'End'
MOCK
chmod +x "$TMP/bin/"*

cat > "$TMP/case/system/controlDict" <<'DICT'
FoamFile { version 2.0; format ascii; class dictionary; object controlDict; }
solver multiphaseEuler;
DICT
cat > "$TMP/case/system/cfdw-eulerian.properties" <<'META'
schema=1
physics_model=eulerian
solver=multiphaseEuler
phase_count=2
phase.0=water
alpha.water=0.5
phase.1=air
alpha.air=0.5
META
cat > "$TMP/case/constant/phaseProperties" <<'DICT'
phases (water air);
water
{
    type purePhaseModel;
}
air
{
    type purePhaseModel;
}
DICT
for file in system/fvSchemes system/fvSolution system/cfdworkbenchEulerianDiagnostics \
    constant/momentumTransfer constant/heatTransfer constant/g 0/p_rgh \
    0/alpha.water 0/U.water 0/e.water 0/alpha.air 0/U.air 0/e.air \
    constant/physicalProperties.water constant/momentumTransport.water \
    constant/physicalProperties.air constant/momentumTransport.air; do
    mkdir -p "$TMP/case/$(dirname "$file")"
    printf 'type SchillerNaumann; type constantCoefficient; fields (alpha.water);\n' > "$TMP/case/$file"
done
cat > "$TMP/case/system/cfdworkbenchEulerianDiagnostics" <<'DICT'
fields (alpha.water);
fields (alpha.air);
DICT
cat > "$TMP/case/constant/momentumTransfer" <<'DICT'
water.air
{
    type SchillerNaumann;
}
water.air.virtualMass
{
    type constantCoefficient;
}
DICT

PATH="$TMP/bin:$PATH" bash "$ROOT/scripts/validate-eulerian-foundation14.sh" "$TMP/case" > "$TMP/validation.out"
grep -q 'runtime smoke checks completed successfully' "$TMP/validation.out"
grep -q 'Solver module:     multiphaseEuler' "$TMP/validation.out"
echo 'Eulerian Foundation 14 validation-script mock: PASS (script flow only; no real OpenFOAM execution).'
