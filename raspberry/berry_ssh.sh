#!/bin/bash

# Open a shell in the Raspberry Pi, selected by the argument:
# 4 (default), 4w, 3, 3w, where "w" is the Wi-Fi address

case "${1:-4}" in
4) HOST=pi@192.168.1.38 ;;
4w) HOST=pi@192.168.1.40 ;;
3) HOST=pi@192.168.1.189 ;;
3w) HOST=pi@192.168.1.66 ;;
*) echo "Usage: $0 [4|4w|3|3w]" >&2; exit 1 ;;
esac

sshpass -p advance ssh "$HOST"
