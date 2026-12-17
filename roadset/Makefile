# Builds build/peeps_roads.grf, the road art and the Street, Road and Motorway road types. Rerun
# tools/roadset/junction_sprites.py <option> after picking a junction look.
SOURCES := $(wildcard src/*.pnml)
# The system nmlc is older than the one the other sets build with.
NMLC ?= uvx --from nml==0.9.0 nmlc
GRF := build/peeps_roads.grf

.DELETE_ON_ERROR:

$(GRF): build/peeps_roads.nml lang/english.lng $(wildcard ../art/road_junctions/*/sprites*.png)
	$(NMLC) -c --cache-dir=build/cache --lang-dir=lang --grf=$@ $<

build/peeps_roads.nml: $(SOURCES)
	@mkdir -p build
	cpp -nostdinc -undef -x c -I src -o $@ src/peeps_roads.pnml

clean:
	rm -rf build

.PHONY: clean
