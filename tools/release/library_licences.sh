#!/usr/bin/env bash
# library_licences.sh <package dir>: the licences of the system's libraries that the Linux game brings in lib/. Runs in
# the container they come from, and stops at a library with no licence.
set -euo pipefail

libraries=$1/lib
licences=$1/licences/libraries
mkdir -p "$licences"

licences_of() { rpm -ql "$1" | grep -E '^/usr/share/licenses/.*/.+' || true; }

for library in "$libraries"/*; do
	name=$(basename "$library")
	# The workflow builds fluidsynth itself.
	if [ -L "$library" ] || [[ $name == libfluidsynth.* ]]; then
		continue
	fi
	package=$(rpm -qf --qf '%{NAME}' "/usr/lib64/$name")
	source=$(rpm -q --qf '%{SOURCERPM}' "$package")
	texts=$(licences_of "$package")
	if [ -z "$texts" ]; then
		# A package can leave them to another one made from the same source.
		sibling=$(rpm -qa --qf '%{SOURCERPM} %{NAME}\n' | awk -v source="$source" '$1 == source { print $2 }')
		texts=$(for other in $sibling; do licences_of "$other"; done)
	fi
	if [ -z "$texts" ]; then
		echo "no licence for $name of $package" >&2
		exit 1
	fi
	rpm -q --qf "$name, %{NAME} %{VERSION}, %{LICENSE}, source %{SOURCERPM} of AlmaLinux 8\n" "$package" >> "$licences/system.txt"
	sort -u <<< "$texts" | while read -r text; do
		cp --dereference "$text" "$licences/$package-$(basename "$text").txt"
	done
done
