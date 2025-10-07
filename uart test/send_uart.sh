#!/bin/bash
# send_uart.sh
# Usage: ./send_uart.sh <serial_device> "<command_payload>"
# Example: ./send_uart.sh /dev/ttyUSB0 "TIME/"

SERIAL="$1"
PAYLOAD="$2"

if [ -z "$SERIAL" ] || [ -z "$PAYLOAD" ]; then
    echo "Usage: $0 <serial_device> <payload>"
    exit 1
fi

# --- Calcola checksum: somma modulo 256 di tutti i byte ASCII ---
csum=0
for (( i=0; i<${#PAYLOAD}; i++ )); do
    c=$(printf "%d" "'${PAYLOAD:$i:1}")
    csum=$(( (csum + c) % 256 ))
done

# Correzione se csum == 0 || 2 || 3
if [ "$csum" -eq 0 ] || [ "$csum" -eq 2 ] || [ "$csum" -eq 3 ]; then
    csum=$((csum + 10))
fi

printf "Payload: '%s'\n" "$PAYLOAD"
printf "Checksum: 0x%02X (%d)\n" "$csum" "$csum"

# --- Converti checksum in ottale ---
octal_csum=$(printf '%03o' "$csum")

# --- Componi pacchetto e invialo su seriale ---
# STX = 0x02, ETX = 0x03
printf "\x02%s" "$PAYLOAD" > "$SERIAL"
printf "\\$octal_csum" > "$SERIAL"
printf "\x03" > "$SERIAL"

echo "Pacchetto inviato su $SERIAL"
