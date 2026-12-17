# Builds build/peeps_road_vehicles.grf, the road vehicles (GPL v2, see COPYING). tools/road_vehicles.py writes the
# vehicles from tools/vehiclesets/figures.py and the cut art, and make reruns it when any of them changes, a sheet
# included, since a sheet change regenerates the pnml.
SOURCES := src/peeps_road_vehicles.pnml src/road_vehicles.pnml
GENERATOR_INPUTS := tools/road_vehicles.py ../tools/roadset/front_reach.py ../tools/vehiclesets/figures.py ../tools/industrysets/vehicles.py \
	../industryset/src/cargos.pnml ../jgrpp/src/table/pricebase.h \
	$(wildcard ../art/*/sprites.json ../art/*/*_sprites.png $(foreach v,big_bus coach electric_bus private_cars,../art/$(v)/*/sprites.json ../art/$(v)/*/*_sprites.png))
# The system nmlc is older than the one the other sets build with.
NMLC ?= uvx --from nml==0.9.0 nmlc
GRF := build/peeps_road_vehicles.grf

.DELETE_ON_ERROR:

$(GRF): build/peeps_road_vehicles.nml lang/english.lng build/purchase.png
	$(NMLC) -c --cache-dir=build/cache --lang-dir=lang --grf=$@ $<

build/peeps_road_vehicles.nml: $(SOURCES)
	@mkdir -p build
	cpp -nostdinc -undef -x c -I src -o $@ src/peeps_road_vehicles.pnml

src/road_vehicles.pnml lang/english.lng build/purchase.png &: $(GENERATOR_INPUTS)
	uv run tools/road_vehicles.py

clean:
	rm -rf build

.PHONY: clean
