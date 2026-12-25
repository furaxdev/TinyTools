#!/bin/sh
# Boots the kernel in QEMU and waits for the expected line on the serial port.
cd "$(dirname "$0")/.." || exit 1
expected="TinyTools OS"

if ! command -v qemu-system-x86_64 >/dev/null; then
	echo "ERREUR : qemu-system-x86_64 manque (apt-get install qemu-system-x86)" >&2
	exit 1
fi

log=$(mktemp)
qemu-system-x86_64 -display none -serial "file:$log" -monitor none -no-reboot \
	-kernel build/os/kernel &
pid=$!
trap 'kill $pid 2>/dev/null; rm -f "$log"' EXIT

# Up to 10 s; stops early if QEMU exits (triple fault with -no-reboot).
i=0
while [ $i -lt 100 ]; do
	if tr -d '\r' < "$log" | grep -qx "$expected"; then
		echo "OK : « $expected » reçu sur le port série"
		exit 0
	fi
	kill -0 $pid 2>/dev/null || break
	sleep 0.1
	i=$((i + 1))
done

echo "ÉCHEC : « $expected » attendu, reçu :" >&2
cat -v "$log" >&2
exit 1
