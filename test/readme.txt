UART Protocol & Test Script
===========================

Protocol Description

This ESP32 firmware implements a framed UART protocol based on ASCII text commands.

UART Packet Format:

[STX][payload + TERMINATION_CHAR][checksum][ETX]

- STX (0x02) → Start of packet
- payload → ASCII command, e.g., TIME/ or START:TREAT1/
- TERMINATION_CHAR (/) → Ends the payload
- checksum → Sum modulo 256 of all payload bytes (with correction if 0, 2, or 3)
- ETX (0x03) → End of packet

Token separators:
- / and : separate tokens within the payload
- Example: START:TREAT1/ → token1=START, token2=TREAT1

---

Main Commands

Command                     Format                        Description
TIME                         TIME/                          Requests current time, triggers EVT_PROTOCOL_REQ_GET_TIME event
START                        START:<treat>/                 Starts a treatment, stores name and timestamp
STOP                         STOP/                           Stops the treatment and calculates consumed time
STONGO                       STONGO/                         Stops and immediately restarts the timer
CONN                         CONN/                           Checks WiFi and backend status, responds with CNN:0|1|2
REGISTER_TREATMENT           REGISTER_TREATMENT:<treat>:<sec>/  Registers a treatment with already consumed time
WMNGR                        WMNGR/                          Starts WiFi config portal, responds with ACK

Note: Most commands do not reply via UART unless explicitly specified (CONN, WMNGR).

---

Command Sending Script (send_uart.sh)

A Bash script that:

1. Takes the serial device and the command to send as input.
2. Automatically calculates the checksum according to the firmware logic.
3. Builds the complete packet [STX][payload+terminator][checksum][ETX].
4. Sends the packet over the chosen serial port.

Usage examples:

// Setup UART correctly before send commands
stty -F /dev/ttyUSB0 115200 cs8 -cstopb -parenb

chmod +x send_uart.sh
./send_uart.sh /dev/ttyUSB0 "TIME/"
./send_uart.sh /dev/ttyUSB0 "START:TREAT1/"

The script prints:
- Sent payload
- Calculated checksum
- Confirmation of transmission on the serial port