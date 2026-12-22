#!/bin/bash
# Spielt homematic_wochenprogramm in den Home-Assistant-Container ein.
set -e
BASIS="${BASIS:?}"
D=docker; docker ps >/dev/null 2>&1 || D="sudo docker"
C=$($D ps --format '{{.Names}} {{.Image}}' | grep -iE 'home-?assistant' | head -1 | cut -d' ' -f1)
[ -n "$C" ] || { echo "FEHLER: Home-Assistant-Container nicht gefunden"; exit 1; }
echo "Container: $C"
$D exec -i "$C" bash -s -- "$BASIS" <<'IN'
set -e
Z=/config/custom_components/homematic_wochenprogramm
mkdir -p "$Z"
for f in __init__.py manifest.json services.yaml; do wget -q -O "$Z/$f" "$1/homematic_wochenprogramm/$f"; done
cd /config
if ! grep -q '^homematic_wochenprogramm:' configuration.yaml; then
  cp configuration.yaml configuration.yaml.vor_wochenprogramm
  printf '\nhomematic_wochenprogramm:\n' >> configuration.yaml
fi
if ! python3 -m homeassistant --script check_config -c /config > /tmp/pruefung.txt 2>&1 || grep -qi 'homematic_wochenprogramm.*\(error\|not found\)\|Failed config' /tmp/pruefung.txt; then
  [ -f configuration.yaml.vor_wochenprogramm ] && cp configuration.yaml.vor_wochenprogramm configuration.yaml
  echo "FEHLER: Pruefung nicht bestanden, alles zurueckgesetzt"; tail -20 /tmp/pruefung.txt; exit 1
fi
IN
$D restart "$C" >/dev/null
echo "=== FERTIG, Home Assistant startet neu ==="
