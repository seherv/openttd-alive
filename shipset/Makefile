# Builds build/peeps_ships.grf, the ships (GPL v2, see COPYING). tools/ships.py writes the ships from
# tools/vehiclesets/figures.py and the cut art in art/ships, and make reruns it when any of them changes.
SOURCES := src/peeps_ships.pnml src/ships.pnml
GENERATOR_INPUTS := tools/ships.py ../tools/vehiclesets/figures.py ../vehicleset/tools/road_vehicles.py \
	../industryset/src/cargos.pnml ../jgrpp/src/table/pricebase.h ../art/ships/sprites.json $(wildcard ../art/ships/*_sprites.png)
# The system nmlc is older than the one the other sets build with.
NMLC ?= uvx --from nml==0.9.0 nmlc
GRF := build/peeps_ships.grf

.DELETE_ON_ERROR:

$(GRF): build/peeps_ships.nml lang/english.lng
	$(NMLC) -c --cache-dir=build/cache --lang-dir=lang --grf=$@ $<

build/peeps_ships.nml: $(SOURCES)
	@mkdir -p build
	cpp -nostdinc -undef -x c -I src -o $@ src/peeps_ships.pnml

src/ships.pnml lang/english.lng &: $(GENERATOR_INPUTS)
	uv run tools/ships.py

clean:
	rm -rf build

.PHONY: clean
