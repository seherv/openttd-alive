# Builds build/peeps_trains.grf, the trains (GPL v2, see COPYING). tools/trains.py writes the trains from
# tools/vehiclesets/figures.py and the cut art in art/trains, and make reruns it when any of them changes.
SOURCES := src/peeps_trains.pnml src/trains.pnml
GENERATOR_INPUTS := tools/trains.py ../tools/vehiclesets/figures.py ../vehicleset/tools/road_vehicles.py \
	../industryset/src/cargos.pnml ../jgrpp/src/table/pricebase.h ../art/trains/sprites.json ../art/trains/trains_sprites.png
# The system nmlc is older than the one the other sets build with.
NMLC ?= uvx --from nml==0.9.0 nmlc
GRF := build/peeps_trains.grf

.DELETE_ON_ERROR:

$(GRF): build/peeps_trains.nml lang/english.lng
	$(NMLC) -c --cache-dir=build/cache --lang-dir=lang --grf=$@ $<

build/peeps_trains.nml: $(SOURCES)
	@mkdir -p build
	cpp -nostdinc -undef -x c -I src -o $@ src/peeps_trains.pnml

src/trains.pnml lang/english.lng &: $(GENERATOR_INPUTS)
	uv run tools/trains.py

clean:
	rm -rf build

.PHONY: clean
