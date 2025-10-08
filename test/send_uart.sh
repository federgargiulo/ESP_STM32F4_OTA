#!/bin/bash
# send_uart.sh
# Usage: ./send_uart.sh <serial_device> "<command_payload>"
# Example: ./send_uart.sh /dev/ttyUSB0 "TIME/"

SERIAL="$1"
PAYLOAD="$2"

if [ -z "$SERIAL" ] || [ -z "$PAYLOAD" ]; then
    echo "Usage: $0 <serial_device> \"<payload>\""
    exit 1
fi

# --- Set the serial interface ---
stty -F "$SERIAL" 115200 cs8 -cstopb -parenb

# --- Calculate payload length ---
payload_len=${#PAYLOAD}

# --- Compute checksum over (len + payload) ---
csum=$payload_len
for (( i=0; i<payload_len; i++ )); do
    c=$(printf "%d" "'${PAYLOAD:$i:1}")
    csum=$(( (csum + c) % 256 ))
done
if [ "$csum" -eq 0 ] || [ "$csum" -eq 2 ] || [ "$csum" -eq 3 ]; then
    csum=$((csum + 10))
fi

printf "Payload: '%s'\n" "$PAYLOAD"
printf "Length: %d bytes\n" "$payload_len"
printf "Checksum: 0x%02X (%d)\n" "$csum" "$csum"

# --- Build and send packet ---
# Format: 0x02 <len> <payload> <crc> 0x03

{
    printf "\x02"                                           # Start of packet (STX)
    printf "$(printf '\\x%02X' "$payload_len")"             # Payload length byte
    printf "%s" "$PAYLOAD"                                  # Payload data
    printf "$(printf '\\x%02X' "$csum")"                    # CRC (len + payload)
    printf "\x03"                                           # End of packet (ETX)
} > "$SERIAL"

echo "Sent "$(( $payload_len + 1 ))" + 2 bytes to $SERIAL"
