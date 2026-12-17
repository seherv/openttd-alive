# Sourced by run.sh in dredge mode. The ShipDepth AI is company 1, an idle AI company 2. Lane A runs north from the 9 m
# quay's water through its 7 m ring to the 20 m sea at x 135, lane B west at y 80 meets the terraform limit, and lane C at
# y 82 meets no money. Every lane is dug from 7 m to 9 m, so each tile costs the same.

# Company 2, whose dig of company 1's plateau canal is refused, and BendsIdle, the idle AI it runs.
DREDGE_START='start_ai BendsIdle'

# A 7 m ring off the north shore around DigQuay, where cap_dig (main.nut DIG_ROUTES) waits capped for a full load.
DREDGE_RING='peeps_shipdepth set 100 20 120 27 70'

# Logged each month into m<N>.txt.
DREDGE_LINES=$'peeps_dredge info\npeeps_dredge depth 135 62 135 65\npeeps_dredge depth 118 80 131 80\npeeps_dredge depth 118 82 121 82\npeeps_dredge depth 160 33 161 36'

# Month 2: the refusals (land, already deep, off the 0.5 m steps, past the cap, another company's canal), each logged
# between two info lines. Month 2 also puts a little wood at DigQuay, under cap_dig's cap. Month 3: lane A's price
# list, then lane A dug, then the ring under cap_dig. Month 4: the save the second run loads, then wood for a full load. Month 5:
# the terraform limit cut to 2 tiles, month 6: lane B refused by it, then the limit back. Month 7: no money and lane C
# refused. Month 9: money again and lane C dug.
DREDGE_STEPS=$'2 script d2.txt
2 peeps_dredge info
2 peeps_dredge 1 dig 150 70 150 70 90
2 peeps_dredge 1 dig 110 70 110 70 90
2 peeps_dredge 1 dig 135 62 135 62 87
2 peeps_dredge 1 dig 135 62 135 62 150
2 peeps_dredge 2 dig 160 33 161 36 60
2 peeps_dredge info
2 peeps_dredge depth 135 62 135 65
2 peeps_dredge depth 160 33 161 36
2 script
2 peeps_waiting DigQuay WOOD 100
3 script d3.txt
3 peeps_dredge info
3 peeps_dredge 1 price 135 62 135 65
3 peeps_dredge 1 dig 135 62 135 65 90
3 peeps_dredge info
3 peeps_dredge depth 135 62 135 65
3 script
3 script ring.txt
3 peeps_shipdepth
3 peeps_dredge 1 dig 104 21 116 27 90
3 peeps_shipdepth
3 script
4 save dredge_mid
4 peeps_waiting DigQuay WOOD 20000
5 setting construction.terraform_per_64k_frames 0
5 setting construction.terraform_frame_burst 2
6 script d6.txt
6 peeps_dredge info
6 peeps_dredge 1 dig 118 80 131 80 90
6 peeps_dredge info
6 peeps_dredge depth 118 80 131 80
6 script
6 setting construction.terraform_per_64k_frames 4194304
6 setting construction.terraform_frame_burst 4096
7 script d7.txt
7 setting difficulty.infinite_money false
7 peeps_wear money 1 1000
7 peeps_dredge info
7 peeps_dredge 1 dig 118 82 121 82 90
7 peeps_dredge info
7 peeps_dredge depth 118 82 121 82
7 script
9 script d9.txt
9 peeps_wear money 1 1000000000
9 peeps_dredge info
9 peeps_dredge 1 dig 118 82 121 82 90
9 peeps_dredge info
9 peeps_dredge depth 118 82 121 82
9 script'

# dredge_reload_scripts <scripts dir>: the second run loads the month 4 save, logs lane A at load and a month on into
# r<N>.txt and quits.
dredge_reload_scripts() {
	local scripts=$1
	{
		echo "script r0.txt"
		echo "getdate"
		printf '%s\n' "$DREDGE_LINES"
		echo "script"
		echo "schedule on-next-calendar-month scripts/r1.scr"
	} > "$scripts/game_start.scr"
	{
		echo "script r1.txt"
		echo "getdate"
		echo "check_caches"
		printf '%s\n' "$DREDGE_LINES"
		echo "script"
		echo "quit"
	} > "$scripts/r1.scr"
}
