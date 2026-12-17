# Builds build/peeps_aircraft.grf, the aircraft (GPL v3, see COPYING). tools/aircraft.py writes the aircraft from
# tools/vehiclesets/figures.py and the cut art in art/aircraft, and make reruns it when any of them changes.
SOURCES := src/peeps_aircraft.pnml src/aircraft.pnml
GENERATOR_INPUTS := tools/aircraft.py ../tools/vehiclesets/figures.py ../vehicleset/tools/road_vehicles.py \
	../industryset/src/cargos.pnml ../jgrpp/src/table/pricebase.h ../art/aircraft/sprites.json ../art/aircraft/aircraft_sprites.png ../art/aircraft/av_turbogo.wav \
	../art/aircraft/av_landturbo.wav
# The system nmlc is older than the one the other sets build with.
NMLC ?= uvx --from nml==0.9.0 nmlc
GRF := build/peeps_aircraft.grf

.DELETE_ON_ERROR:

$(GRF): build/peeps_aircraft.nml lang/english.lng
	$(NMLC) -c --cache-dir=build/cache --lang-dir=lang --grf=$@ $<

build/peeps_aircraft.nml: $(SOURCES)
	@mkdir -p build
	cpp -nostdinc -undef -x c -I src -o $@ src/peeps_aircraft.pnml

src/aircraft.pnml lang/english.lng &: $(GENERATOR_INPUTS)
	uv run tools/aircraft.py

clean:
	rm -rf build

.PHONY: clean
